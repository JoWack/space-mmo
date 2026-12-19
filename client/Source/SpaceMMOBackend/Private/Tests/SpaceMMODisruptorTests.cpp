#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "SpaceMMOAbilityTestWorld.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCombatHud.h"
#include "SpaceMMOCreatureBrain.h"
#include "SpaceMMODisruptorAbility.h"
#include "SpaceMMOMarkLayer.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMOShockActor.h"
#include "SpaceMMOShockArcs.h"
#include "StaticMeshResources.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 231, step 5: Disruptor bolt, used through GAS as its key uses it. A test world is both the player's machine and the
 * server; what crosses the network is the playtest's to show (tools/playtest/scenarios/disruptor.py).
 */
namespace SpaceMMODisruptorTests
{
	using namespace SpaceMMOAbilityTestWorld;

	const TArray<FString> OnQ = {TEXT("disruptor_bolt"), FString(), FString()};
	const TArray<FString> VentOnQ = {TEXT("vent"), FString(), FString()};

	void ReadyAgain(const FPerson& Person)
	{
		Person.Abilities->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(SpaceMMO::AbilityTags::CooldownDisruptor));
	}

	ASpaceMMOShockActor* ShockOf(UWorld& World, const bool bBurst)
	{
		for (TActorIterator<ASpaceMMOShockActor> It(&World); It; ++It)
		{
			if (!It->IsActorBeingDestroyed() && (It->GetPool() == nullptr) == bBurst)
			{
				return *It;
			}
		}

		return nullptr;
	}

	/** How many of the strips are of any size, which is how many are seen. */
	int32 StripsSeen(const USpaceMMOShockArcs& Arcs)
	{
		int32 Seen = 0;

		for (int32 Index = 0; Index < Arcs.GetInstanceCount(); ++Index)
		{
			FTransform At;
			Arcs.GetInstanceTransform(Index, At, true);
			Seen += At.GetScale3D().X > 0.001 ? 1 : 0;
		}

		return Seen;
	}

	const FSpaceMMODealtHit* LastHit(const FPerson& Person)
	{
		return Person.Combat->GetRecentHits().IsEmpty() ? nullptr : &Person.Combat->GetRecentHits().Last();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMODisruptorInterruptsTest,
	"SpaceMMO.Disruptor.InterruptsAndSlows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMODisruptorInterruptsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMODisruptorTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	AllowFighting(World);

	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Shooter = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	const FPerson Target = Join(World, *Planet, Spot.At, Spot.Across, 10.0, EBackendFaction::B, 2);

	if (!TestTrue(TEXT("Both stand there with abilities"), Shooter.IsWhole() && Target.IsWhole()))
	{
		return false;
	}

	const auto Took = [](const FPerson& Person) { return Plenty - Person.Combat->GetHealth(); };
	const FVector Aim = Chest(*Target.Pawn);

	TestFalse(TEXT("Without it equipped, it is not used"), Shooter.Combat->UseDisruptorForTest(Aim));
	Shooter.Combat->EquipForTest(OnQ);
	TestTrue(TEXT("Equipped, they have it"), Shooter.Combat->AbilityOn(0).bGranted);

	// On somebody doing nothing: hurt and slowed, and nothing is said of an interruption.
	TestTrue(TEXT("It is used"), Shooter.Combat->UseDisruptorForTest(Aim));
	const int32 Bolt = Took(Target);
	AddInfo(FString::Printf(TEXT("It took %d, at %.1f heat."), Bolt, Shooter.Combat->HeatNow()));
	TestTrue(TEXT("It hurts as a bolt does, not as a charge"), Bolt > 0 && Bolt <= 110);
	TestEqual(TEXT("And heats as one"), static_cast<double>(Shooter.Combat->HeatNow()), 8.0, 1e-3);
	TestEqual(TEXT("It waits fifteen seconds"), static_cast<double>(Shooter.Combat->AbilityOn(0).SecondsLeft), 15.0, 1e-3);
	TestEqual(TEXT("They are slowed three seconds"), Target.Abilities->SlowSecondsLeft(), 3.0, 1e-3);
	TestEqual(TEXT("To seven tenths"), Target.Abilities->SpeedFactor(), 0.7, 1e-9);
	TestEqual(TEXT("And not marked"), Target.Abilities->MarkSecondsLeft(), 0.0);
	TestTrue(TEXT("Nothing was interrupted"), Target.Combat->GetInterruptedSeconds() < 0.0);

	if (const FSpaceMMODealtHit* const Hit = LastHit(Shooter); TestNotNull(TEXT("The shooter is told of the hit"), Hit))
	{
		TestFalse(TEXT("And of no interruption"), Hit->bInterrupted);
	}

	// The body that walks, and what its owner's machine is sent.
	Target.Combat->PassSpeedOnForTest();
	TestEqual(TEXT("Their legs are told"), Target.Pawn->GetSpeedFactor(), 0.7, 1e-9);
	Target.Pawn->StepForTest(1.0 / 60.0);
	const FCharacterNetState Sent = Target.Pawn->GetNetStateForTest();
	TestEqual(TEXT("And the owner's machine"), static_cast<double>(Sent.SpeedFactor), 0.7, 1e-6);

	const FPerson Owner = Join(World, *Planet, Spot.At, Spot.Across, 30.0, EBackendFaction::B, 3);
	Owner.Pawn->TakeNetStateForTest(Sent, 1.0 / 60.0);
	TestEqual(TEXT("Which walks by it too, or it would be pulled back at every word"), Owner.Pawn->GetSpeedFactor(), 0.7, 1e-6);

	// It took where they stand with the rest of it, and would be shot in their place.
	Owner.Pawn->Destroy();

	// A second one lasts longer and slows no more.
	World.TimeSeconds += 2.0;
	ReadyAgain(Shooter);
	TestTrue(TEXT("Used again"), Shooter.Combat->UseDisruptorForTest(Aim));
	TestEqual(TEXT("Three seconds from now"), Target.Abilities->SlowSecondsLeft(), 3.0, 1e-3);
	TestEqual(TEXT("And no slower"), Target.Abilities->SpeedFactor(), 0.7, 1e-9);

	// A charge others can see is stopped, and its release after that is nothing at all.
	Target.Combat->BeginChargeForTest();
	Target.Combat->HoldPressForTest(World.GetRealTimeSeconds());
	World.TimeSeconds += 0.9;
	ReadyAgain(Shooter);
	const float Heat = Target.Combat->HeatNow();
	TestTrue(TEXT("Used on a charge"), Shooter.Combat->UseDisruptorForTest(Aim));
	TestFalse(TEXT("The server's charge is over"), Target.Combat->IsChargingOnServerForTest());
	TestFalse(TEXT("Nobody is shown it any more"), Target.Combat->GetChargeTellForTest().IsCharging());
	TestFalse(TEXT("Their own press is dropped"), Target.Combat->IsPressHeldForTest());
	TestTrue(TEXT("They are told, with the ring"), Target.Combat->GetInterruptedSeconds() >= 0.0 && Target.Combat->WasChargeInterrupted());

	if (const FSpaceMMODealtHit* const Hit = LastHit(Shooter); TestNotNull(TEXT("The shooter is told of the hit"), Hit))
	{
		TestTrue(TEXT("And that it interrupted"), Hit->bInterrupted);
	}

	const int32 ShooterTook = Took(Shooter);
	Target.Combat->ServerFireForTest(Chest(*Shooter.Pawn), 901, true);
	TestEqual(TEXT("A release already on its way hurts nobody"), Took(Shooter), ShooterTook);
	TestEqual(TEXT("And costs nothing"), static_cast<double>(Target.Combat->HeatNow()), static_cast<double>(Heat), 1e-3);
	Target.Combat->ServerFireForTest(Chest(*Shooter.Pawn), 902, false);
	TestTrue(TEXT("Their next shot is their own again"), Took(Shooter) > ShooterTook);

	// A press a tap's length old may be a shot about to leave: it is let be.
	World.TimeSeconds += 5.0;
	ReadyAgain(Shooter);
	Target.Combat->BeginChargeForTest();
	World.TimeSeconds += FSpaceMMOCharge::TapSeconds * 0.5;
	TestTrue(TEXT("Used on a press just begun"), Shooter.Combat->UseDisruptorForTest(Aim));
	TestTrue(TEXT("Which goes on"), Target.Combat->IsChargingOnServerForTest());
	TestFalse(TEXT("And is not said to have been stopped"), LastHit(Shooter) != nullptr && LastHit(Shooter)->bInterrupted);

	// A Vent in its flare goes nowhere, and its heat and its wait are spent.
	World.TimeSeconds += 5.0;
	ReadyAgain(Shooter);
	Target.Combat->EquipForTest(VentOnQ);
	Shooter.Pawn->ResumeAt(FSystemCoordinate(Target.Pawn->GetSystemPosition().Kilometres - Spot.Across * 3.0 / 1000.0));
	FSpaceMMOHeatState Hot;
	Hot.Heat = 80.0;
	Hot.DrainFromSeconds = 1.0e6;
	SetPrivate<FSpaceMMOHeatState>(Target.Combat, TEXT("HeatState"), Hot);
	TestTrue(TEXT("They vent"), Target.Combat->UseVentForTest() && Target.Combat->IsVentingForTest());
	World.TimeSeconds += 0.1;
	TestTrue(TEXT("Used on it"), Shooter.Combat->UseDisruptorForTest(Chest(*Target.Pawn)));
	TestFalse(TEXT("It is stopped"), Target.Combat->IsVentingForTest());
	TestFalse(TEXT("With no ring to break"), Target.Combat->WasChargeInterrupted());
	TestTrue(TEXT("The shooter is told"), LastHit(Shooter) != nullptr && LastHit(Shooter)->bInterrupted);
	const int32 Unhurt = Took(Shooter);
	World.TimeSeconds += 1.0;
	Target.Combat->WatchVentForTest();
	TestEqual(TEXT("No blast comes"), Took(Shooter), Unhurt);
	TestTrue(TEXT("The heat is gone and the wait is on"), Target.Combat->HeatNow() < 1.0f && Target.Combat->AbilityOn(0).SecondsLeft > 14.0f);

	// Overheated, it is not used, and stays ready.
	ReadyAgain(Shooter);
	FSpaceMMOHeatState Locked;
	Locked.LockedUntilSeconds = World.TimeSeconds + 1000.0;
	SetPrivate<FSpaceMMOHeatState>(Shooter.Combat, TEXT("HeatState"), Locked);
	TestFalse(TEXT("Overheated, it is refused"), Shooter.Combat->UseDisruptorForTest(Chest(*Target.Pawn)));
	TestEqual(TEXT("And stays ready"), static_cast<double>(Shooter.Combat->AbilityOn(0).SecondsLeft), 0.0, 1e-6);
	SetPrivate<FSpaceMMOHeatState>(Shooter.Combat, TEXT("HeatState"), FSpaceMMOHeatState());

	// One it kills is slowed no longer.
	SetPrivate<int32>(Target.Combat, TEXT("StoredHealth"), 5);
	TestTrue(TEXT("Used on somebody nearly dead"), Shooter.Combat->UseDisruptorForTest(Chest(*Target.Pawn)));
	TestTrue(TEXT("It kills them"), Target.Combat->IsDeadForTest());
	TestEqual(TEXT("The dead are not slowed"), Target.Abilities->SlowSecondsLeft(), 0.0);
	Target.Combat->PassSpeedOnForTest();
	TestEqual(TEXT("Nor are they when they rise"), Target.Pawn->GetSpeedFactor(), 1.0, 1e-9);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMODisruptorCreatureTest,
	"SpaceMMO.Disruptor.StopsACreaturesBlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMODisruptorCreatureTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMODisruptorTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	const FSpot Spot = OnThePlanet(*Planet);
	const double Radius = Planet->GetPlanetConfig().RadiusKilometres * 1000.0;
	const FPerson Shooter = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	ASpaceMMOCreatureActor* const Predator = Beast(World, *Planet, Spot, 30.0);

	if (!TestTrue(TEXT("The shooter stands there"), Shooter.IsWhole()) || !TestNotNull(TEXT("And a Predator"), Predator))
	{
		return false;
	}

	Shooter.Combat->EquipForTest(OnQ);

	// Its middle, wherever it has got to.
	const auto Middle = [&]
	{
		FVector Back = FVector::ZeroVector;
		FVector Front = FVector::ZeroVector;
		double Thick = 0.0;
		TestTrue(TEXT("It can be shot"), Predator->ShotCapsule(Back, Front, Thick));

		return (Back + Front) * 0.5;
	};

	const auto Run = [&](const double Seconds)
	{
		const FVector From = Predator->GetDirection();

		for (double Done = 0.0; Done < Seconds - 1e-6; Done += 1.0 / 60.0)
		{
			World.TimeSeconds += 1.0 / 60.0;
			Predator->Tick(1.0f / 60.0f);
		}

		return FCreatureBrain::GroundMetres(From, Predator->GetDirection(), Radius);
	};

	// Somebody to hunt, whom it is angry at: it comes at them, at its run.
	TestFalse(TEXT("With no blow on its way there is nothing to stop"), Predator->Interrupt());
	TestTrue(TEXT("Used on it"), Shooter.Combat->UseDisruptorForTest(Middle()));
	TestTrue(TEXT("It is hurt"), Predator->GetHealth() < Plenty);

	const USpaceMMOAbilitySystemComponent* const Theirs = USpaceMMOAbilitySystemComponent::Of(Predator);
	TestTrue(TEXT("And slowed"), Theirs != nullptr && Theirs->SpeedFactor() < 0.71);
	TestFalse(TEXT("And nothing is said to be stopped"), LastHit(Shooter) != nullptr && LastHit(Shooter)->bInterrupted);

	Run(0.5);
	const double Slow = Run(0.5) / 0.5;
	const_cast<USpaceMMOAbilitySystemComponent*>(Theirs)->ClearAfflictions();
	const double Free = Run(0.5) / 0.5;
	AddInfo(FString::Printf(TEXT("It runs at %.2f m/s slowed and %.2f free."), Slow, Free));
	TestTrue(TEXT("It runs, free"), Free > 2.0);
	TestEqual(TEXT("Slowed, at seven tenths of that"), Slow / Free, 0.7, 0.03);

	// A blow on its way never lands.
	Predator->BeginBlowForTest(0.3);
	ReadyAgain(Shooter);
	TestTrue(TEXT("Used as it swings"), Shooter.Combat->UseDisruptorForTest(Middle()));
	TestEqual(TEXT("The blow is gone"), Predator->GetBlowsDueForTest(), 0);
	TestTrue(TEXT("And the shooter is told"), LastHit(Shooter) != nullptr && LastHit(Shooter)->bInterrupted);
	const double Flinching = Run(0.3);
	TestTrue(*FString::Printf(TEXT("It stands through its flinch (%.3f m)"), Flinching), Flinching < 0.01);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMODisruptorLookTest,
	"SpaceMMO.Disruptor.AsDrawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMODisruptorLookTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMODisruptorTests;

	// The look in its byte, apart from a bolt's and from every beam's.
	TestFalse(TEXT("It is no beam"), ASpaceMMOBoltActor::IsBeamLook(ASpaceMMOBoltActor::DisruptorLook));
	TestTrue(TEXT("The least beam is not it"), ASpaceMMOBoltActor::PackLook(true, 0.0) != ASpaceMMOBoltActor::DisruptorLook);
	TestTrue(TEXT("Nor is a bolt"), ASpaceMMOBoltActor::PackLook(false, 0.0) != ASpaceMMOBoltActor::DisruptorLook);

	// The assets, read from themselves.
	const UMaterial* const ArcLook = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_ShockArc.M_ShockArc"));
	const UMaterial* const PoolLook = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_ShockPool.M_ShockPool"));
	float Value = -1.0f;

	if (TestNotNull(TEXT("The arcs' material exists"), ArcLook))
	{
		TestTrue(TEXT("It may be drawn on instances, or the engine draws its grey grid"), ArcLook->bUsedWithInstancedStaticMeshes != 0);
		TestTrue(TEXT("It glows by itself"), ArcLook->GetShadingModels().HasShadingModel(MSM_Unlit));
		TestTrue(TEXT("Its strength is the game's"), ArcLook->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Strength")), Value));
	}

	if (TestNotNull(TEXT("The pool's material exists"), PoolLook))
	{
		TestEqual(TEXT("It is a decal"), PoolLook->MaterialDomain.GetValue(), MD_DeferredDecal);
		TestTrue(TEXT("Its strength is the game's"), PoolLook->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Strength")), Value));
	}

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	UWorld& World = *Scoped.World;
	AllowFighting(World);

	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* const Holder = World.SpawnActor<AActor>(Spawn);
	USpaceMMOShockArcs* const Arcs = NewObject<USpaceMMOShockArcs>(Holder);
	Arcs->RegisterComponent();

	// The plane's V must run across a strip, since the material puts the core down the middle of V: read off the mesh, as
	// the other way round it would draw each strip as a bright dash.
	if (const UStaticMesh* const Plane = Arcs->GetStaticMesh(); TestNotNull(TEXT("A strip is the plane"), Plane))
	{
		const FStaticMeshLODResources& Mesh = Plane->GetRenderData()->LODResources[0];

		for (uint32 Index = 0; Index < Mesh.VertexBuffers.PositionVertexBuffer.GetNumVertices(); ++Index)
		{
			const FVector3f At = Mesh.VertexBuffers.PositionVertexBuffer.VertexPosition(Index);
			const FVector2f UV = Mesh.VertexBuffers.StaticMeshVertexBuffer.GetVertexUV(Index, 0);

			TestEqual(TEXT("V runs across it, along Y"), FMath::Abs(UV.Y - 0.5f), FMath::Abs(At.Y) / 100.0f, 0.01f);
			TestTrue(TEXT("And tells one side from the other"), (UV.Y > 0.5f) == (At.Y > 0.0f) || (UV.Y > 0.5f) == (At.Y < 0.0f));
		}

		int32 AlongX = 0;

		for (uint32 Index = 0; Index < Mesh.VertexBuffers.PositionVertexBuffer.GetNumVertices(); ++Index)
		{
			const FVector3f At = Mesh.VertexBuffers.PositionVertexBuffer.VertexPosition(Index);
			const FVector2f UV = Mesh.VertexBuffers.StaticMeshVertexBuffer.GetVertexUV(Index, 0);
			const FVector3f First = Mesh.VertexBuffers.PositionVertexBuffer.VertexPosition(0);
			const FVector2f FirstUV = Mesh.VertexBuffers.StaticMeshVertexBuffer.GetVertexUV(0, 0);

			// Two corners that differ only along X must have the one V.
			AlongX += FMath::Abs(At.Y - First.Y) < 1.0f && FMath::Abs(UV.Y - FirstUV.Y) > 0.01f ? 1 : 0;
		}

		TestEqual(TEXT("V does not change along X, the strip's length"), AlongX, 0);
	}

	// One arc: from its one end to its other, a jag between, faced at the eye and pulled toward it.
	FSpaceMMOShockArc One;
	One.From = FVector(1000.0, 0.0, 0.0);
	One.To = FVector(1000.0, 70.0, 0.0);
	const FVector Eye(0.0, 35.0, 50.0);
	const TArray<FVector> Corners = USpaceMMOShockArcs::Corners(One, 5);
	TestTrue(TEXT("It begins and ends where it is told"), Corners[0].Equals(One.From, 0.01) && Corners.Last().Equals(One.To, 0.01));
	double Strayed = 0.0;

	for (const FVector& Corner : Corners)
	{
		Strayed = FMath::Max(Strayed, FMath::PointDistToSegment(Corner, One.From, One.To));
	}

	TestTrue(*FString::Printf(TEXT("And strays between, within bounds (%.1f cm)"), Strayed), Strayed > 3.0 && Strayed <= 0.25 * 70.0 * 1.5);
	TestTrue(TEXT("The same shape is the same arc"), USpaceMMOShockArcs::Corners(One, 5)[3].Equals(Corners[3], 1e-6));
	TestFalse(TEXT("The next is another"), USpaceMMOShockArcs::Corners(One, 6)[3].Equals(Corners[3], 0.5));

	Arcs->Draw({One}, Eye, 5, 0.5f);
	TestEqual(TEXT("One arc's strips are seen"), StripsSeen(*Arcs), USpaceMMOShockArcs::Pieces);
	FTransform Strip;
	Arcs->GetInstanceTransform(0, Strip, true);
	TestTrue(TEXT("A strip's width is square across the eye's view of it"),
		FMath::Abs(FVector::DotProduct(Strip.GetUnitAxis(EAxis::Y), (Eye - Strip.GetLocation()).GetSafeNormal())) < 0.01);
	TestTrue(TEXT("And is a forearm nearer it, in front of any body"),
		FVector::Distance(Eye, Strip.GetLocation()) < FVector::Distance(Eye, One.From) - 25.0);
	Arcs->Draw({}, Eye, 6, 0.0f);
	TestTrue(TEXT("None drawn, none seen"), StripsSeen(*Arcs) == 0 && !Arcs->IsVisible());

	// Over somebody: from the bolt on, fewer as it runs out, and gone with the slow.
	const FSpot Spot = OnThePlanet(*Planet);
	const FPerson Shooter = Join(World, *Planet, Spot.At, Spot.Across, 0.0, EBackendFaction::A, 1);
	const FPerson Target = Join(World, *Planet, Spot.At, Spot.Across, 12.0, EBackendFaction::B, 2);
	Shooter.Combat->EquipForTest(OnQ);

	// Its own bolt, seen by the shooter on the press.
	TestTrue(TEXT("It is used"), Shooter.Combat->UseDisruptorForTest(Chest(*Target.Pawn)));
	ASpaceMMOBoltActor* Bolt = nullptr;

	for (TActorIterator<ASpaceMMOBoltActor> It(&World); It; ++It)
	{
		Bolt = It->IsDisruptor() ? *It : Bolt;
	}

	if (TestNotNull(TEXT("A Disruptor bolt is drawn"), Bolt) && TestNotNull(TEXT("With arcs of its own"), Bolt->GetArcs()))
	{
		const FLinearColor Colour = Bolt->GetShotColour();
		TestTrue(TEXT("In ice, not the bolt's orange"), Colour.B > Colour.R * 2.0f);

		Bolt->Tick(0.005f);
		TestTrue(TEXT("Arcs round it as it flies"), !Bolt->HasLanded() && Bolt->GetArcs()->GetArcsDrawn() == 3);
		Bolt->Tick(0.03f);
		TestTrue(TEXT("And out of where it lands"), Bolt->HasLanded() && Bolt->GetArcs()->GetArcsDrawn() == ASpaceMMOBoltActor::ShockArcs);
		TestTrue(TEXT("With a light"), Bolt->IsFlashing());
		Bolt->Tick(1.0f);
		TestTrue(TEXT("And then it is gone"), Bolt->IsActorBeingDestroyed());
	}

	TestTrue(TEXT("More as it lands"), ASpaceMMOShockActor::ArcsOver(2.9) > ASpaceMMOShockActor::ArcsOver(2.5));
	TestTrue(TEXT("Fewer as it ends"), ASpaceMMOShockActor::ArcsOver(2.5) > ASpaceMMOShockActor::ArcsOver(0.2));
	TestEqual(TEXT("None once over"), ASpaceMMOShockActor::ArcsOver(0.0), 0);

	TWeakObjectPtr<ASpaceMMOShockActor> Look;
	ASpaceMMOShockActor::FollowSlow(*Target.Pawn, Target.Pawn->GetBodyMesh(), Look);

	if (TestTrue(TEXT("Slowed, they are drawn so"), Look.IsValid()))
	{
		AddInfo(FString::Printf(TEXT("%d arcs over them."), Look->GetArcs()->GetArcsDrawn()));
		TestTrue(TEXT("With light under them"), Look->GetPool() != nullptr);

		if (Look->GetPool() != nullptr)
		{
			TestTrue(TEXT("Looking into the ground"),
				FVector::DotProduct(Look->GetPool()->GetForwardVector(), -Target.Pawn->GetActorUpVector()) > 0.999);
		}

		// The bodies of a headless test have no mesh when there is none on disk; with one, its arcs are on it.
		if (Target.Pawn->GetBodyMesh() != nullptr && Target.Pawn->GetBodyMesh()->GetNumBones() > 0)
		{
			TestTrue(TEXT("Arcs over the body and on the ground"), Look->GetArcs()->GetArcsDrawn() >= 3);
			Target.Pawn->GetBodyMesh()->SetVisibility(false);
			Look->Tick(0.01f);
			TestEqual(TEXT("None over a body not drawn, as in first person"), Look->GetArcs()->GetArcsDrawn(), 0);
			Target.Pawn->GetBodyMesh()->SetVisibility(true);
		}
		else
		{
			AddError(TEXT("The body has no bones, so its arcs were never looked at."));
		}

		const ASpaceMMOShockActor* const Was = Look.Get();
		ASpaceMMOShockActor::FollowSlow(*Target.Pawn, Target.Pawn->GetBodyMesh(), Look);
		TestTrue(TEXT("One of them, not one a frame"), Look.Get() == Was);

		World.TimeSeconds += 3.1;
		Look->Tick(0.01f);
		TestTrue(TEXT("Gone with the slow"), !Look.IsValid() || Look->IsActorBeingDestroyed());
	}

	TWeakObjectPtr<ASpaceMMOShockActor> None;
	ASpaceMMOShockActor::FollowSlow(*Target.Pawn, Target.Pawn->GetBodyMesh(), None);
	TestFalse(TEXT("And none over somebody who is not slowed"), None.IsValid());

	// The words, as the mock has them.
	float Word = 0.0f;
	float Break = 0.0f;
	USpaceMMOMarkLayer::InterruptedAt(0.0, Word, Break);
	TestTrue(TEXT("Whole at once, the ring only beginning to go"), Word == 1.0f && Break == 0.0f);
	USpaceMMOMarkLayer::InterruptedAt(0.79, Word, Break);
	TestTrue(TEXT("Still there when the ring has gone"), Word == 1.0f && Break == 1.0f);
	USpaceMMOMarkLayer::InterruptedAt(1.21, Word, Break);
	TestTrue(TEXT("And gone"), Word == 0.0f);
	USpaceMMOMarkLayer::InterruptedAt(-1.0, Word, Break);
	TestTrue(TEXT("Never interrupted, nothing"), Word == 0.0f && Break == 1.0f);

	double Risen = 0.0;
	float Opacity = 0.0f;
	USpaceMMOCombatHud::InterruptedAt(0.7, Risen, Opacity);
	TestTrue(TEXT("The shooter's has risen and is whole"), Risen > 26.9 && Opacity == 1.0f);
	USpaceMMOCombatHud::InterruptedAt(1.0, Risen, Opacity);
	TestTrue(TEXT("And goes a little after the number"), Opacity > 0.4f && Opacity < 0.6f);
	USpaceMMOCombatHud::InterruptedAt(-1.0, Risen, Opacity);
	TestEqual(TEXT("And is not there for a hit that stopped nothing"), Opacity, 0.0f);

	return true;
}

#endif
