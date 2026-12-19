#include "Components/StaticMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOBackendTypes.h"
#include "SpaceMMOCharge.h"
#include "SpaceMMOCombatRules.h"
#include "SpaceMMOCombatTestWorld.h"
#include "SpaceMMOCreatureActor.h"
#include "SpaceMMOFightSubsystem.h"
#include "SpaceMMOHeat.h"
#include "SpaceMMOMarkLayer.h"
#include "SpaceMMOPinpointAbility.h"
#include "SpaceMMOPlayerState.h"
#include "SpaceMMORenderOrigin.h"
#include "TimerManager.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 233, step 2: Pinpoint, used through GAS as its key uses it, against people and a creature stood on a test world's
 * planet. A test world is both the player's machine and the server, so one press runs both halves; what crosses the
 * network is the playtest's to show (tools/playtest/scenarios/pinpoint.py).
 */
namespace SpaceMMOPinpointTests
{
	using namespace SpaceMMOCombatTestWorld;

	constexpr int32 Plenty = 5000;

	FSpaceMMOHeavyRates Heavy()
	{
		FSpaceMMOHeavyRates Rates;
		Rates.ChargeSeconds = 1.5f;
		Rates.DamagePercent = 300;
		Rates.Heat = 25.0f;
		Rates.Pierces = 1;

		return Rates;
	}

	FSpaceMMOHeatRates Heat()
	{
		FSpaceMMOHeatRates Rates;
		Rates.PerShot = 8.0f;
		Rates.DrainPerSecond = 20.0f;
		Rates.DrainDelaySeconds = 0.6f;
		Rates.OverheatSeconds = 3.0f;

		return Rates;
	}

	/** Somebody stood there with a player behind them, so with abilities, and a Laser Rifle. */
	struct FPerson
	{
		ASpaceMMOCharacterPawn* Pawn = nullptr;
		USpaceMMOCombatComponent* Combat = nullptr;
		USpaceMMOAbilitySystemComponent* Abilities = nullptr;

		bool IsWhole() const { return Pawn != nullptr && Combat != nullptr && Abilities != nullptr; }
	};

	FPerson Join(UWorld& World, const ASpaceMMOPlanetActor& Planet, const FVector& Spot, const FVector& Across,
		const double Metres, const EBackendFaction Side, const int32 CharacterId)
	{
		FPerson Person;
		Person.Pawn = Stand(World, Planet, Spot, Across, Metres, Side);

		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		APlayerController* const Controller = World.SpawnActor<APlayerController>(Spawn);
		Spawn.Owner = Controller;
		ASpaceMMOPlayerState* const Player = World.SpawnActor<ASpaceMMOPlayerState>(Spawn);

		if (Person.Pawn == nullptr || Controller == nullptr || Player == nullptr)
		{
			return Person;
		}

		Controller->PlayerState = Player;

		// Possession may turn or move them, so they are put back where they were stood.
		const FSystemCoordinate Stood = Person.Pawn->GetSystemPosition();
		Controller->Possess(Person.Pawn);
		Person.Pawn->ResumeAt(Stood);

		// Somebody at this machine's keyboard: without one, and with no network, the engine calls a controller nobody's
		// own, and GAS lets only a player's own machine press a predicted ability.
		Controller->Player = NewObject<ULocalPlayer>(GEngine);

		Person.Combat = Person.Pawn->FindComponentByClass<USpaceMMOCombatComponent>();
		Person.Abilities = USpaceMMOAbilitySystemComponent::Of(Person.Pawn);
		Person.Combat->ArmForTest(CharacterId, TEXT("laser_rifle"), 55, Plenty, Heavy(), Heat());

		return Person;
	}

	/** Faction A's space, where they stand: A may shoot first there, and whoever was shot may answer. */
	void AllowFighting(UWorld& World)
	{
		FSpaceMMOFactionSpace Space;
		Space.Capital = FSystemCoordinate(FVector(1.0e6, 0.0, 0.0));
		Space.SafeRadiusKilometres = 1.0;
		Space.ContestedRadiusKilometres = 2.0;
		Space.FactionADirection = FVector(-1.0, 0.0, 0.0);
		Space.RetaliationWindow = FTimespan::FromSeconds(300.0);

		World.GetSubsystem<USpaceMMOFightSubsystem>()->SetSpaceForTest(Space);
	}

	/** Pinpoint on Q and nothing else, as the API sends it. */
	const TArray<FString> OnQ = {TEXT("pinpoint"), FString(), FString()};

	struct FSpot
	{
		FVector At;
		FVector Across;
	};

	FSpot OnThePlanet(const ASpaceMMOPlanetActor& Planet)
	{
		const FVector Up = FVector(0.3, 1.0, 0.2).GetSafeNormal();

		return {FPlanetTerrain::SurfacePosition(Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), Up).Kilometres,
			FVector::CrossProduct(Up, FVector::UpVector).GetSafeNormal()};
	}

	void Ready(const FPerson& Person)
	{
		Person.Abilities->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(SpaceMMO::AbilityTags::CooldownPinpoint));
		SetPrivate<FSpaceMMOHeatState>(Person.Combat, TEXT("HeatState"), FSpaceMMOHeatState());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPinpointMarksTheFirstTest,
	"SpaceMMO.Pinpoint.MarksTheFirstItHits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPinpointMarksTheFirstTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOPinpointTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	AllowFighting(*Scoped.World);

	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Shooter = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	const FPerson Near = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 5.0, EBackendFaction::B, 2);
	const FPerson Far = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 10.0, EBackendFaction::B, 3);

	if (!TestTrue(TEXT("All three stand there with abilities"), Shooter.IsWhole() && Near.IsWhole() && Far.IsWhole()))
	{
		return false;
	}

	// Having it.
	TestTrue(TEXT("Nobody has it before the server gives it"), Shooter.Combat->PinpointCooldownSeconds() < 0.0);
	Shooter.Combat->EquipForTest({FString(), FString(), FString()});
	TestTrue(TEXT("Nor does a Laser Rifle give it with nothing equipped"), Shooter.Combat->PinpointCooldownSeconds() < 0.0);
	Shooter.Combat->EquipForTest(OnQ);
	Shooter.Combat->EquipForTest(OnQ);
	TestEqual(TEXT("Equipped, they have it, once however often their status is read"), Shooter.Abilities->GetActivatableAbilities().Num(), 1);
	TestEqual(TEXT("Ready"), Shooter.Combat->PinpointCooldownSeconds(), 0.0, 1e-6);

	const FVector Aim = Chest(*Far.Pawn);

	// The first: a full charge's beam at once, through the near one, marking only them.
	TestTrue(TEXT("It is used"), Shooter.Combat->UsePinpointForTest(Aim));

	const int32 NearFirst = Plenty - Near.Combat->GetHealth();
	const int32 FarFirst = Plenty - Far.Combat->GetHealth();

	AddInfo(FString::Printf(TEXT("Unmarked, the near one took %d and the far one %d."), NearFirst, FarFirst));

	TestTrue(TEXT("Without a charge held, it did a full charge's damage, not a bolt's"), NearFirst >= 150);
	TestTrue(TEXT("And pierced to the far one"), FarFirst >= 150);
	TestEqual(TEXT("Its heat is a full charge's"), static_cast<double>(Shooter.Combat->GetHeatStateForTest().Heat), 25.0, 1e-3);
	TestEqual(TEXT("The near one is marked for six seconds"), Near.Abilities->MarkSecondsLeft(), 6.0, 1e-3);
	TestTrue(TEXT("By the tag the hit rule reads"), Near.Abilities->HasMatchingGameplayTag(SpaceMMO::AbilityTags::Marked));
	TestEqual(TEXT("The far one is not"), Far.Abilities->MarkSecondsLeft(), 0.0, 1e-6);
	TestEqual(TEXT("Nor is the shooter"), Shooter.Abilities->DamageTakenPercent(), 100);
	TestTrue(TEXT("The shooter's brackets go on the near one"), Shooter.Combat->GetLastMarked() == Near.Pawn);

	// Its cooldown.
	TestEqual(TEXT("It waits twelve seconds"), Shooter.Combat->PinpointCooldownSeconds(), 12.0, 1e-3);
	TestFalse(TEXT("Used again at once, it is refused"), Shooter.Combat->UsePinpointForTest(Aim));
	TestEqual(TEXT("And nothing was fired"), Plenty - Near.Combat->GetHealth(), NearFirst);

	// The mark's worth, which the first beam's own hit did not have.
	Ready(Shooter);
	TestTrue(TEXT("Ready again, it is used"), Shooter.Combat->UsePinpointForTest(Aim));

	const int32 NearSecond = Plenty - NearFirst - Near.Combat->GetHealth();
	const int32 FarSecond = Plenty - FarFirst - Far.Combat->GetHealth();

	AddInfo(FString::Printf(TEXT("Marked, the near one took %d; the far one, not marked, %d."), NearSecond, FarSecond));

	TestTrue(TEXT("Marked, the near one takes fifteen percent more"), FMath::Abs(NearSecond - NearFirst * 1.15) <= 1.0);
	TestEqual(TEXT("The far one takes what they did"), FarSecond, FarFirst);

	// Overheated, it waits, and its cooldown is not spent on nothing.
	Ready(Shooter);
	FSpaceMMOHeatState Locked;
	Locked.LockedUntilSeconds = 1000.0;
	SetPrivate<FSpaceMMOHeatState>(Shooter.Combat, TEXT("HeatState"), Locked);
	TestFalse(TEXT("Overheated, it is refused"), Shooter.Combat->UsePinpointForTest(Aim));
	TestEqual(TEXT("And stays ready"), Shooter.Combat->PinpointCooldownSeconds(), 0.0, 1e-6);

	// The mark runs out: by the effect's own time, and the one everyone is sent with it.
	// Two frames, since a timer set before the first is only taken up in it, and the manager ticks once a frame.
	Scoped.World->GetTimerManager().Tick(0.0f);
	++GFrameCounter;
	Scoped.World->TimeSeconds += 6.1;
	Scoped.World->GetTimerManager().Tick(6.1f);
	TestEqual(TEXT("After six seconds, nothing is left of it to draw"), Near.Abilities->MarkSecondsLeft(), 0.0, 1e-6);
	TestEqual(TEXT("And they take what anyone does"), Near.Abilities->DamageTakenPercent(), 100);

	// Killed, the mark goes with them; their own cooldowns do not.
	Ready(Shooter);
	TestTrue(TEXT("Used again"), Shooter.Combat->UsePinpointForTest(Aim));
	TestEqual(TEXT("They are marked again"), Near.Abilities->DamageTakenPercent(), 115);

	Near.Combat->EquipForTest(OnQ);
	TestTrue(TEXT("The near one uses theirs"), Near.Combat->UsePinpointForTest(Chest(*Shooter.Pawn)));

	Ready(Shooter);
	SetPrivate<int32>(Near.Combat, TEXT("StoredHealth"), 10);
	TestTrue(TEXT("And again"), Shooter.Combat->UsePinpointForTest(Aim));
	TestTrue(TEXT("Which kills them"), Near.Combat->IsDeadForTest());
	TestEqual(TEXT("Dead, they carry no mark"), Near.Abilities->MarkSecondsLeft(), 0.0, 1e-6);
	TestEqual(TEXT("Nor its worth"), Near.Abilities->DamageTakenPercent(), 100);
	TestTrue(TEXT("Their own cooldown still runs"), Near.Combat->PinpointCooldownSeconds() > 11.0);
	TestFalse(TEXT("And dead, they cannot use it"), Near.Combat->MayUseFocusedAbility());

	// Put away.
	Shooter.Combat->ArmForTest(1, FString(), 0, Plenty, FSpaceMMOHeavyRates(), FSpaceMMOHeatRates());
	Shooter.Combat->EquipForTest({});
	TestTrue(TEXT("Without the rifle, they do not have it"), Shooter.Combat->PinpointCooldownSeconds() < 0.0);
	TestFalse(TEXT("And cannot use it"), Shooter.Combat->UsePinpointForTest(Aim));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPinpointMarksACreatureTest,
	"SpaceMMO.Pinpoint.MarksACreature",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPinpointMarksACreatureTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOPinpointTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Shooter = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);

	FBackendCreatureKind Kind;
	Kind.Key = TEXT("creature_rooftop_predator");
	Kind.Name = TEXT("Rooftop Predator");
	Kind.Asset = TEXT("RooftopPredator");
	Kind.Health = Plenty;

	const FVector There = (Spot.At + Spot.Across * 8.0 / 1000.0 - Planet->GetPlanetConfig().Centre.Kilometres).GetSafeNormal();

	FBackendCreatureZone Zone;
	Zone.Key = TEXT("test_zone");
	Zone.BodyKey = Planet->BodyKey;
	Zone.CreatureKey = Kind.Key;
	Zone.Count = 1;
	Zone.RadiusMetres = 50.0;
	Zone.Direction = There;

	ASpaceMMOCreatureActor* const Predator = Scoped.World->SpawnActorDeferred<ASpaceMMOCreatureActor>(
		ASpaceMMOCreatureActor::StaticClass(), FTransform::Identity, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!TestTrue(TEXT("The shooter stands there"), Shooter.IsWhole()) || !TestNotNull(TEXT("And a Predator"), Predator))
	{
		return false;
	}

	Predator->StartOnServer(Kind, Zone, 0, There, 1);
	Predator->FinishSpawning(FTransform::Identity);

	FVector Back;
	FVector Front;
	double Radius = 0.0;

	if (!TestTrue(TEXT("It can be shot"), Predator->ShotCapsule(Back, Front, Radius)))
	{
		return false;
	}

	const FVector Aim = (Back + Front) * 0.5;
	const USpaceMMOAbilitySystemComponent* const Effects = USpaceMMOAbilitySystemComponent::Of(Predator);

	if (!TestNotNull(TEXT("It can hold an effect"), Effects))
	{
		return false;
	}

	Shooter.Combat->EquipForTest(OnQ);
	TestTrue(TEXT("Pinpoint is used on it"), Shooter.Combat->UsePinpointForTest(Aim));

	const int32 First = Plenty - Predator->GetHealth();
	TestTrue(*FString::Printf(TEXT("It takes a full charge's damage (%d)"), First), First >= 150);
	TestEqual(TEXT("And is marked for six seconds"), Effects->MarkSecondsLeft(), 6.0, 1e-3);

	Ready(Shooter);
	TestTrue(TEXT("Again"), Shooter.Combat->UsePinpointForTest(Aim));

	const int32 Second = Plenty - First - Predator->GetHealth();
	TestTrue(*FString::Printf(TEXT("Marked, it takes fifteen percent more (%d)"), Second), FMath::Abs(Second - First * 1.15) <= 1.0);

	// To its death, where the mark ends: it stands up again in the same actor.
	for (int32 Shot = 0; Shot < 60 && !Predator->IsDead(); ++Shot)
	{
		Ready(Shooter);
		Shooter.Combat->UsePinpointForTest(Aim);
	}

	TestTrue(TEXT("It dies of them"), Predator->IsDead());
	TestEqual(TEXT("And carries no mark"), Effects->MarkSecondsLeft(), 0.0, 1e-6);
	TestEqual(TEXT("Nor its worth"), Effects->DamageTakenPercent(), 100);

	return true;
}

/* The aim is sent with the press, and a place in the system is worth nothing rounded to a float's few metres. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPinpointAimArrivesTest,
	"SpaceMMO.Pinpoint.ItsAimArrivesWhole",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPinpointAimArrivesTest::RunTest(const FString& Parameters)
{
	const FVector Aim(-120.0123456789, 60.9876543211, 0.000012345678);
	FGameplayEventData Sent = FSpaceMMOAimTargetData::Event(Aim, 41);

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	bool bWritten = false;
	Sent.TargetData.NetSerialize(Writer, nullptr, bWritten);

	FGameplayEventData Arrived;
	FMemoryReader Reader(Bytes);
	bool bRead = false;
	Arrived.TargetData.NetSerialize(Reader, nullptr, bRead);

	const FSpaceMMOAimTargetData* const Data = FSpaceMMOAimTargetData::From(&Arrived);

	if (TestTrue(TEXT("It is written and read by GAS's own serializer"), bWritten && bRead)
		&& TestNotNull(TEXT("And arrives as what was sent"), Data))
	{
		TestTrue(TEXT("The aim to the last digit"), Data->AimKilometres == Aim);
		TestEqual(TEXT("With its shot's number"), Data->Shot, 41);
	}

	// Anything else a client might send instead.
	FGameplayEventData Other;
	Other.TargetData.Add(new FGameplayAbilityTargetData_SingleTargetHit());
	TestNull(TEXT("Another kind of target is not read as one"), FSpaceMMOAimTargetData::From(&Other));
	TestNull(TEXT("Nor is none"), FSpaceMMOAimTargetData::From(nullptr));

	return true;
}

/* The mark as drawn: the shapes as rules, and that a wall hides it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOPinpointMarkIsDrawnTest,
	"SpaceMMO.Pinpoint.TheMarkAsDrawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOPinpointMarkIsDrawnTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOPinpointTests;

	// The diamond empties from the top: its foot stays and its level falls.
	const FVector2D Centre(100.0, 200.0);

	const auto Top = [&Centre](const double Left)
	{
		double Highest = TNumericLimits<double>::Max();

		for (const FVector2D& Corner : USpaceMMOMarkLayer::DiamondFill(Centre, 10.0, Left))
		{
			Highest = FMath::Min(Highest, Corner.Y);
		}

		return Highest;
	};

	TestEqual(TEXT("Full, it reaches the top"), Top(1.0), 190.0, 1e-6);
	TestEqual(TEXT("Three quarters left"), Top(0.75), 195.0, 1e-6);
	TestEqual(TEXT("Half, the middle"), Top(0.5), 200.0, 1e-6);
	TestEqual(TEXT("A quarter"), Top(0.25), 205.0, 1e-6);
	TestEqual(TEXT("And nothing at the end"), USpaceMMOMarkLayer::DiamondFill(Centre, 10.0, 0.0).Num(), 0);

	for (const double Left : {0.25, 0.5, 0.75, 1.0})
	{
		TestTrue(*FString::Printf(TEXT("At %.2f it still has its foot"), Left),
			USpaceMMOMarkLayer::DiamondFill(Centre, 10.0, Left).ContainsByPredicate(
				[](const FVector2D& Corner) { return Corner.Equals(FVector2D(100.0, 210.0), 1e-6); }));
	}

	// The brackets.
	float Spread = 0.0f;
	float Opacity = 0.0f;
	USpaceMMOMarkLayer::BracketsAt(0.0, Spread, Opacity);
	TestTrue(TEXT("The brackets begin wide and solid"), Spread > 1.5f && Opacity == 1.0f);
	USpaceMMOMarkLayer::BracketsAt(USpaceMMOMarkLayer::SnapSeconds, Spread, Opacity);
	TestTrue(TEXT("Are on by the snap's end"), Spread == 1.0f && Opacity == 1.0f);
	USpaceMMOMarkLayer::BracketsAt(USpaceMMOMarkLayer::BracketSeconds, Spread, Opacity);
	TestEqual(TEXT("And gone after"), Opacity, 0.0f);

	TestEqual(TEXT("Seconds are rounded up"), USpaceMMOMarkLayer::SecondsLine(2.1), FString(TEXT("3 s")));
	TestEqual(TEXT("So it never says none while there is one"), USpaceMMOMarkLayer::SecondsLine(0.05), FString(TEXT("1 s")));

	// Cover: seen across open ground, and not through a wall, which is for the Exposed upgrade to buy.
	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Looker = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	const FPerson Marked = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 10.0, EBackendFaction::B, 2);

	if (!TestTrue(TEXT("Both stand there"), Looker.IsWhole() && Marked.IsWhole()))
	{
		return false;
	}

	const FVector From = Chest(*Looker.Pawn);
	const FVector To = Chest(*Marked.Pawn);
	const FVector Line = (To - From).GetSafeNormal();

	TestTrue(TEXT("Across open ground it is seen"), Looker.Combat->IsClearBetween(From, To));

	const USpaceMMORenderOriginSubsystem* const Origin = Scoped.World->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AStaticMeshActor* const Wall = Scoped.World->SpawnActor<AStaticMeshActor>(
		Origin->ToWorldLocation(FSystemCoordinate(From + Line * 6.0 / 1000.0)), FRotationMatrix::MakeFromX(-Line).Rotator(), Spawn);

	UStaticMeshComponent* const Mesh = Wall->GetStaticMeshComponent();
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));

	TestFalse(TEXT("Through a wall it is not"), Looker.Combat->IsClearBetween(From, To));

	return true;
}

/*
 * The abilities are what the API says is equipped (task 231 step 3): on the key it says, kept through a change of key, and
 * with a cooldown that no change of key or weapon shortens. And they are the character's, not the connection's.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOAbilitiesAreWhatIsEquippedTest,
	"SpaceMMO.Abilities.TheyAreWhatIsEquipped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOAbilitiesAreWhatIsEquippedTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOPinpointTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Person = Join(*Scoped.World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);

	if (!TestTrue(TEXT("They stand there with abilities"), Person.IsWhole()))
	{
		return false;
	}

	const auto OnKeys = [&Person]()
	{
		FString Said;

		for (int32 Slot = 0; Slot < FBackendWeaponBuild::SlotCount; ++Slot)
		{
			const FGameplayAbilitySpec* const Spec = Person.Abilities->FindAbilitySpecFromInputID(Slot);
			Said += Spec == nullptr ? TEXT("-") : Spec->Ability->IsA<USpaceMMOPinpointAbility>() ? TEXT("P") : TEXT("?");
		}

		return Said;
	};

	const FVector Aim = Chest(*Person.Pawn) + Spot.Across * 0.05;

	Person.Combat->EquipForTest({FString(), TEXT("pinpoint"), FString()});
	TestEqual(TEXT("On R, where it was equipped, and on no other key"), OnKeys(), FString(TEXT("-P-")));

	// What the ability bar draws (task 231).
	TestTrue(TEXT("The bar has it on R, ready"), Person.Combat->AbilityOn(1).NodeKey == TEXT("pinpoint")
		&& Person.Combat->AbilityOn(1).bGranted && Person.Combat->AbilityOn(1).SecondsLeft == 0.0);
	TestTrue(TEXT("And nothing on Q"), Person.Combat->AbilityOn(0).NodeKey.IsEmpty() && !Person.Combat->AbilityOn(0).bGranted);

	TestTrue(TEXT("Used"), Person.Combat->UsePinpointForTest(Aim));
	TestEqual(TEXT("The bar counts down from twelve"), static_cast<double>(Person.Combat->AbilityOn(1).SecondsLeft), 12.0, 1e-3);
	TestEqual(TEXT("Out of twelve"), static_cast<double>(Person.Combat->AbilityOn(1).CooldownSeconds), 12.0, 1e-3);

	// A client's clock is a guess at the server's, and was 0.2 s behind it in the playtest.
	Scoped.World->TimeSeconds -= 0.2;
	TestTrue(TEXT("With the clock a little behind, GAS says more than twelve"), Person.Combat->PinpointCooldownSeconds() > 12.1);
	TestEqual(TEXT("And the bar twelve"), static_cast<double>(Person.Combat->AbilityOn(1).SecondsLeft), 12.0, 1e-3);
	Scoped.World->TimeSeconds += 0.2;
	TestEqual(TEXT("It waits twelve seconds"), Person.Combat->PinpointCooldownSeconds(), 12.0, 1e-3);

	const FGameplayAbilitySpecHandle Was = Person.Abilities->FindAbilitySpecFromInputID(1)->Handle;
	Person.Combat->EquipForTest({FString(), FString(), TEXT("pinpoint")});
	TestEqual(TEXT("Moved to F"), OnKeys(), FString(TEXT("--P")));
	TestNotNull(TEXT("It is the same one"), Person.Abilities->FindAbilitySpecFromHandle(Was));

	// Off and on again, with one nobody has built in its place meanwhile.
	Person.Combat->EquipForTest({TEXT("vent"), FString(), FString()});
	TestEqual(TEXT("One not built yet gives nothing, and the other is off"), OnKeys(), FString(TEXT("---")));
	TestTrue(TEXT("The bar shows it, as one that cannot be used"),
		Person.Combat->AbilityOn(0).NodeKey == TEXT("vent") && !Person.Combat->AbilityOn(0).bGranted);
	Person.Combat->EquipForTest(OnQ);
	TestEqual(TEXT("Back, on Q"), OnKeys(), FString(TEXT("P--")));
	TestEqual(TEXT("It has as long to wait as it had"), Person.Combat->PinpointCooldownSeconds(), 12.0, 1e-3);
	TestFalse(TEXT("So it cannot be used"), Person.Combat->UsePinpointForTest(Aim));

	// Marked, and then the same connection signs in as somebody else.
	Person.Abilities->Mark(nullptr);
	TestEqual(TEXT("Marked"), Person.Abilities->DamageTakenPercent(), 115);

	Person.Combat->SetCharacter(1, TEXT("The same"));
	TestEqual(TEXT("The same character said again keeps it all"), OnKeys(), FString(TEXT("P--")));
	TestEqual(TEXT("The mark with it"), Person.Abilities->DamageTakenPercent(), 115);

	Person.Combat->SetCharacter(2, TEXT("Somebody else"));
	TestEqual(TEXT("Somebody else has none of it"), OnKeys(), FString(TEXT("---")));
	TestEqual(TEXT("Nor the mark"), Person.Abilities->DamageTakenPercent(), 100);
	TestEqual(TEXT("Nor one to draw"), Person.Abilities->MarkSecondsLeft(), 0.0, 1e-6);

	Person.Combat->EquipForTest(OnQ);
	TestEqual(TEXT("And theirs is ready, whatever the other had used"), Person.Combat->PinpointCooldownSeconds(), 0.0, 1e-6);

	return true;
}

#endif
