#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "SpaceMMOBoltActor.h"
#include "SpaceMMOCombatComponent.h"
#include "SpaceMMOGlow.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORenderOrigin.h"
#include "SpaceMMORifle.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

/*
 * Task 224, piece 3: what a shot looks like where it lands, and the rifle's heat.
 *
 * What a shot stopped on is decided by the same query the server's trace asks, against the test world's own planet and
 * a block put in the way; what a bolt then draws is read off the bolt as it ticks. Whether any of it looks right is the
 * playtest's question, as nothing here renders.
 */
namespace SpaceMMOShotEffectsTests
{
	constexpr float TickSeconds = 1.0f / 60.0f;

	struct FScopedWorld
	{
		UWorld* World = nullptr;

		FScopedWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMOShotEffectsTest"));

			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FScopedWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		const ASpaceMMOPlanetActor* Planet() const
		{
			for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
			{
				return *It;
			}

			return nullptr;
		}
	};

	/** A point on the ground, its up, and a way round the planet to aim along. */
	struct FSpot
	{
		FSystemCoordinate Ground;
		FVector Up = FVector::UpVector;
		FVector Across = FVector::ForwardVector;
	};

	FSpot Spot(const ASpaceMMOPlanetActor& Planet)
	{
		FSpot Out;
		const FVector Direction = FVector(0.3, 1.0, 0.2).GetSafeNormal();

		Out.Ground = FPlanetTerrain::SurfacePosition(Planet.GetPlanetConfig(), Planet.GetTerrainConfig(), Direction);
		Out.Up = Direction;
		Out.Across = FVector::CrossProduct(Out.Up, FVector::UpVector).GetSafeNormal();

		return Out;
	}

	/** Ticks a bolt for some seconds of its own clock, the world's moving with it; false once it is gone. */
	bool Run(UWorld& World, ASpaceMMOBoltActor* Bolt, const double Seconds)
	{
		for (double Done = 0.0; Done < Seconds; Done += TickSeconds)
		{
			if (!IsValid(Bolt) || Bolt->IsActorBeingDestroyed())
			{
				return false;
			}

			World.TimeSeconds += TickSeconds;
			Bolt->Tick(TickSeconds);
		}

		return IsValid(Bolt) && !Bolt->IsActorBeingDestroyed();
	}

	ASpaceMMOBoltActor* Launch(UWorld& World, const FSpot& At, const ESpaceMMOBoltEnd EndedOn, const double MetresAway = 30.0)
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ASpaceMMOBoltActor* const Bolt = World.SpawnActor<ASpaceMMOBoltActor>(Spawn);

		if (Bolt != nullptr)
		{
			const FSystemCoordinate Start(At.Ground.Kilometres + (At.Up * 1.5 - At.Across * MetresAway) / 1000.0);

			Bolt->Launch(Start, At.Ground, EndedOn, EndedOn == ESpaceMMOBoltEnd::Air ? FVector::ZeroVector : At.Up, At.Up);
		}

		return Bolt;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOShotEffectsHeatTest,
	"SpaceMMO.ShotEffects.Heat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOShotEffectsHeatTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMO::Rifle;

	TestEqual(TEXT("One shot from cold"), HeatAfterShot(0.0), HeatPerShot);
	TestEqual(TEXT("It cools by e over the cooling time"), CooledHeat(1.0, HeatCoolSeconds), FMath::Exp(-1.0), 1e-9);
	TestEqual(TEXT("Never more than full"), HeatAfterShot(0.95), 1.0);

	// The rifle's two shots a second, for three seconds and then four more.
	double Heat = 0.0;

	for (int32 Shot = 0; Shot < 6; ++Shot)
	{
		Heat = HeatAfterShot(CooledHeat(Heat, 0.5));
	}

	AddInfo(FString::Printf(TEXT("After three seconds of steady fire: %.3f."), Heat));
	TestTrue(TEXT("Three seconds of steady fire nearly fills it"), Heat > 0.8);

	for (int32 Shot = 0; Shot < 8; ++Shot)
	{
		Heat = HeatAfterShot(CooledHeat(Heat, 0.5));
	}

	TestEqual(TEXT("Steady fire holds it full"), Heat, 1.0);

	// One shot every five seconds never builds anything: each cools away before the next.
	double Slow = 0.0;

	for (int32 Shot = 0; Shot < 10; ++Shot)
	{
		Slow = HeatAfterShot(CooledHeat(Slow, 5.0));
	}

	TestTrue(TEXT("Slow fire stays cool"), Slow < HeatPerShot * 1.2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOShotEffectsAssetsTest,
	"SpaceMMO.ShotEffects.AssetsAreBuilt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOShotEffectsAssetsTest::RunTest(const FString& Parameters)
{
	// What the bolt loads, as SpaceMMOBuildShotEffects saved it: read from the assets, not from the builder's word.
	const UMaterial* const Scorch = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_BoltScorch.M_BoltScorch"));

	if (TestNotNull(TEXT("The scorch material exists"), Scorch))
	{
		TestEqual(TEXT("It is a decal"), Scorch->MaterialDomain.GetValue(), MD_DeferredDecal);

		for (const TCHAR* const Name : {TEXT("Fade"), TEXT("Glow")})
		{
			float Value = -1.0f;
			TestTrue(*FString::Printf(TEXT("It has %s, which the bolt drives"), Name),
				Scorch->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), Value));
		}
	}

	const UMaterial* const DustLook = LoadObject<UMaterial>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/M_BoltDust.M_BoltDust"));

	if (TestNotNull(TEXT("The dust material exists"), DustLook))
	{
		// Niagara's own sprite material is additive: pale dust in it would glow on pale sand rather than dull it.
		TestEqual(TEXT("Dust is see-through, not added light"), DustLook->BlendMode.GetValue(), BLEND_Translucent);
		TestTrue(TEXT("Dust may be drawn on Niagara sprites"), DustLook->bUsedWithNiagaraSprites != 0);
	}

	for (const TCHAR* const Path : {TEXT("/Game/Weapons/LaserRifle/FX/NS_BoltSparks.NS_BoltSparks"),
		TEXT("/Game/Weapons/LaserRifle/FX/NS_BoltDust.NS_BoltDust")})
	{
		const UNiagaraSystem* const System = LoadObject<UNiagaraSystem>(nullptr, Path);

		if (!TestNotNull(*FString::Printf(TEXT("%s exists"), Path), System))
		{
			continue;
		}

		TestEqual(*FString::Printf(TEXT("%s has its one emitter"), Path), System->GetEmitterHandles().Num(), 1);
	}

	const UNiagaraSystem* const Sparks = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Weapons/LaserRifle/FX/NS_BoltSparks.NS_BoltSparks"));

	if (Sparks != nullptr)
	{
		// The planet's down is the game's to say, per burst; without this the sparks fall along the world's Z.
		const FNiagaraVariable Gravity(FNiagaraTypeDefinition::GetVec3Def(), TEXT("User.Gravity"));

		TestTrue(TEXT("The sparks read their gravity from the game"),
			Sparks->GetExposedParameters().IndexOf(Gravity) != INDEX_NONE);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOShotEffectsStoppedOnTest,
	"SpaceMMO.ShotEffects.ShotsSayWhatTheyStoppedOn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOShotEffectsStoppedOnTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOShotEffectsTests;

	FScopedWorld Scoped;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();

	if (!TestNotNull(TEXT("The world has its planet"), Planet))
	{
		return false;
	}

	AActor* const Holder = Scoped.World->SpawnActor<AActor>();
	USpaceMMOCombatComponent* const Combat = NewObject<USpaceMMOCombatComponent>(Holder, TEXT("Combat"));
	Combat->RegisterComponent();

	const FSpot At = Spot(*Planet);
	const FVector Chest = At.Ground.Kilometres + At.Up * 1.5 / 1000.0;

	// Down into the ground ahead, steeply: the ground, its normal up, and the end on the surface itself.
	{
		ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Air;
		FVector Normal = FVector::ZeroVector;
		const FVector Down = (At.Across - At.Up * 1.5).GetSafeNormal();

		const double Clear = Combat->ClearDistanceMetres(Chest, Down, 150.0, &StoppedBy, &Normal);
		const FSystemCoordinate End(Chest + Down * Clear / 1000.0);
		const double Above = FPlanetTerrain::AltitudeAboveGroundKilometres(Planet->GetPlanetConfig(), Planet->GetTerrainConfig(), End) * 100000.0;

		AddInfo(FString::Printf(TEXT("A shot down: stopped by %s after %.2f m, %.2f cm off the surface, normal %.3f up."),
			LexToString(StoppedBy), Clear, Above, FVector::DotProduct(Normal, At.Up)));

		TestEqual(TEXT("A shot into the ground stops on the ground"), StoppedBy, ESpaceMMOBoltEnd::Ground);
		TestTrue(TEXT("Its normal points out of the ground"), FVector::DotProduct(Normal, At.Up) > 0.9);

		// Within two centimetres, where the two-metre walk alone leaves it up to a metre and a half under the ground
		// at this angle, beneath anything a scorch's 8 cm box would reach.
		TestTrue(*FString::Printf(TEXT("It ends on the surface (%.2f cm off)"), Above), FMath::Abs(Above) < 2.0);
	}

	// Into the sky: nothing, all the way.
	{
		ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Ground;
		FVector Normal = FVector::OneVector;

		const double Clear = Combat->ClearDistanceMetres(Chest, (At.Up + At.Across).GetSafeNormal(), 150.0, &StoppedBy, &Normal);

		TestEqual(TEXT("A shot into the sky stops on nothing"), StoppedBy, ESpaceMMOBoltEnd::Air);
		TestEqual(TEXT("And goes its whole range"), Clear, 150.0);
		TestTrue(TEXT("With no normal"), Normal.IsNearlyZero());
	}

	// A block in the way, level with the chest: cover, facing back at the shooter.
	{
		const USpaceMMORenderOriginSubsystem* const Origin = Scoped.World->GetSubsystem<USpaceMMORenderOriginSubsystem>();

		if (!TestNotNull(TEXT("The world has a render origin"), Origin))
		{
			return false;
		}

		const FVector Level = (At.Across - At.Up * FVector::DotProduct(At.Across, At.Up)).GetSafeNormal();
		const FVector BlockAt = Origin->ToWorldLocation(FSystemCoordinate(Chest + Level * 5.0 / 1000.0));

		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		AStaticMeshActor* const Block = Scoped.World->SpawnActor<AStaticMeshActor>(
			BlockAt, FRotationMatrix::MakeFromX(-Level).Rotator(), Spawn);

		UStaticMeshComponent* const Mesh = Block->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));

		ESpaceMMOBoltEnd StoppedBy = ESpaceMMOBoltEnd::Air;
		FVector Normal = FVector::ZeroVector;

		const double Clear = Combat->ClearDistanceMetres(Chest, Level, 150.0, &StoppedBy, &Normal);

		AddInfo(FString::Printf(TEXT("A shot at a block 5 m off: stopped by %s after %.2f m, normal %.3f back along the shot."),
			LexToString(StoppedBy), Clear, -FVector::DotProduct(Normal, Level)));

		TestEqual(TEXT("A shot at a block stops on cover"), StoppedBy, ESpaceMMOBoltEnd::Cover);
		TestTrue(TEXT("At its near face"), FMath::IsNearlyEqual(Clear, 4.5, 0.05));
		TestTrue(TEXT("Its normal faces the shooter"), FVector::DotProduct(Normal, Level) < -0.9);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOShotEffectsLandingsTest,
	"SpaceMMO.ShotEffects.BoltLandings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpaceMMOShotEffectsLandingsTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOShotEffectsTests;

	FScopedWorld Scoped;
	UWorld& World = *Scoped.World;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();
	const USpaceMMORenderOriginSubsystem* const Origin = World.GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (!TestNotNull(TEXT("The world has its planet"), Planet) || !TestNotNull(TEXT("And a render origin"), Origin))
	{
		return false;
	}

	const FSpot At = Spot(*Planet);
	const FVector GroundWorld = Origin->ToWorldLocation(At.Ground);

	// The ground: a flash, sparks, dust and a scorch, the scorch outliving the rest and gone by its five seconds.
	{
		ASpaceMMOBoltActor* const Bolt = Launch(World, At, ESpaceMMOBoltEnd::Ground);

		if (!TestNotNull(TEXT("A bolt spawns"), Bolt))
		{
			return false;
		}

		TestTrue(TEXT("It flies"), Run(World, Bolt, 0.005));
		TestFalse(TEXT("Not landed in flight"), Bolt->HasLanded());
		TestNull(TEXT("No scorch in flight"), Bolt->GetScorch());

		TestTrue(TEXT("It is still there just after landing"), Run(World, Bolt, 0.02));
		TestTrue(TEXT("It has landed"), Bolt->HasLanded());
		TestTrue(TEXT("It flashes"), Bolt->IsFlashing());

		const double FlashAcross = Bolt->GetFlash()->Bounds.BoxExtent.GetMax() * 2.0;
		AddInfo(FString::Printf(TEXT("The landing's flash: %.1f cm across, %.1f cm from the end."), FlashAcross,
			FVector::Dist(Bolt->GetFlash()->Bounds.Origin, GroundWorld)));
		TestTrue(*FString::Printf(TEXT("The flash is no bigger than a plate (%.1f cm)"), FlashAcross), FlashAcross < 35.0);
		TestNotNull(TEXT("Sparks"), Bolt->GetSparks());
		TestNotNull(TEXT("Dust"), Bolt->GetDust());

		if (const UDecalComponent* const Scorch = Bolt->GetScorch(); TestNotNull(TEXT("A scorch"), Scorch))
		{
			const UMaterialInstanceDynamic* const Look = Cast<UMaterialInstanceDynamic>(Scorch->GetDecalMaterial());

			TestTrue(TEXT("Drawn in the scorch material"), Look != nullptr && Look->Parent != nullptr
				&& Look->Parent->GetName() == TEXT("M_BoltScorch"));
			TestTrue(TEXT("Where the shot ended"), FVector::Dist(Scorch->GetComponentLocation(), GroundWorld) < 1.0);
			TestTrue(TEXT("Projected into the ground"),
				FVector::DotProduct(Scorch->GetForwardVector(), -At.Up) > 0.99);

			float Glow = 0.0f;
			Look->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Glow")), Glow);
			TestTrue(*FString::Printf(TEXT("Glowing as it lands (%.2f)"), Glow), Glow > 0.8f);
		}

		TestTrue(TEXT("Still there at 3 s"), Run(World, Bolt, 3.0));
		TestFalse(TEXT("The flash is long over"), Bolt->IsFlashing());

		if (const UDecalComponent* const Scorch = Bolt->GetScorch(); TestNotNull(TEXT("The scorch lasts"), Scorch))
		{
			float Glow = 1.0f;
			float Fade = 0.0f;
			const UMaterialInstanceDynamic* const Look = Cast<UMaterialInstanceDynamic>(Scorch->GetDecalMaterial());
			Look->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Glow")), Glow);
			Look->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Fade")), Fade);

			TestEqual(TEXT("Cooled by 3 s"), Glow, 0.0f);
			TestTrue(*FString::Printf(TEXT("Still whole at 3 s (%.2f)"), Fade), Fade > 0.95f);
		}

		TestFalse(TEXT("Gone by 5 s"), Run(World, Bolt, 2.1));
	}

	// Open air: nothing where it stops, and gone as soon as it gets there.
	{
		ASpaceMMOBoltActor* const Bolt = Launch(World, At, ESpaceMMOBoltEnd::Air);

		Run(World, Bolt, 0.04);
		TestTrue(TEXT("A miss arrives"), IsValid(Bolt) && Bolt->HasLanded());

		if (IsValid(Bolt) && !Bolt->IsActorBeingDestroyed())
		{
			TestFalse(TEXT("A miss does not flash"), Bolt->IsFlashing());
			TestNull(TEXT("A miss throws no sparks"), Bolt->GetSparks());
			TestNull(TEXT("A miss leaves no scorch"), Bolt->GetScorch());
		}

		TestFalse(TEXT("A miss is gone once it arrives"), Run(World, Bolt, 0.05));
	}

	// Cover: a flash and sparks, no dust or scorch, gone when the sparks are.
	{
		ASpaceMMOBoltActor* const Bolt = Launch(World, At, ESpaceMMOBoltEnd::Cover);

		Run(World, Bolt, 0.04);
		TestTrue(TEXT("Cover flashes"), Bolt->IsFlashing());
		TestNotNull(TEXT("Cover throws sparks"), Bolt->GetSparks());
		TestNull(TEXT("Cover raises no dust"), Bolt->GetDust());
		TestNull(TEXT("Cover keeps no scorch"), Bolt->GetScorch());
		TestTrue(TEXT("Still there while its sparks are"), Run(World, Bolt, 0.4));
		TestFalse(TEXT("Gone after its sparks"), Run(World, Bolt, 0.3));
	}

	// Slowed for pictures, every part slows: Niagara keeps its own clock, and once only the bolt's was slowed, so a
	// slowed picture showed no sparks or dust at all, which read as their not being drawn.
	{
		IConsoleVariable* const Speed = IConsoleManager::Get().FindConsoleVariable(TEXT("SpaceMMO.ShotEffects.Speed"));

		if (TestNotNull(TEXT("SpaceMMO.ShotEffects.Speed exists"), Speed))
		{
			Speed->Set(0.05f, ECVF_SetByConsole);

			ASpaceMMOBoltActor* const Bolt = Launch(World, At, ESpaceMMOBoltEnd::Ground);
			// 30 m at 750 m/s is 0.04 s of the bolt's clock, twenty times that of the world's.
			Run(World, Bolt, 30.0 / ASpaceMMOBoltActor::SpeedMetresPerSecond / 0.05 + 0.1);

			if (TestTrue(TEXT("A slowed bolt lands"), IsValid(Bolt) && Bolt->HasLanded()) && TestNotNull(TEXT("with sparks"), Bolt->GetSparks())
				&& TestNotNull(TEXT("and dust"), Bolt->GetDust()))
			{
				AddInfo(FString::Printf(TEXT("Slowed to 0.05: sparks at %.3f, dust at %.3f."),
					Bolt->GetSparks()->GetCustomTimeDilation(), Bolt->GetDust()->GetCustomTimeDilation()));
				TestEqual(TEXT("Its sparks are slowed with it"), Bolt->GetSparks()->GetCustomTimeDilation(), 0.05f, 0.001f);
				TestEqual(TEXT("and its dust"), Bolt->GetDust()->GetCustomTimeDilation(), 0.05f, 0.001f);
			}

			Speed->Set(1.0f, ECVF_SetByConsole);
			Run(World, Bolt, 0.1);
			TestTrue(TEXT("Back at full speed, so are they"), !IsValid(Bolt) || Bolt->GetSparks() == nullptr
				|| FMath::IsNearlyEqual(Bolt->GetSparks()->GetCustomTimeDilation(), 1.0f));
			Run(World, Bolt, 6.0);
		}
	}

	// Twenty shots into the ground in a few seconds: sixteen scorches kept, the first four gone.
	{
		TArray<ASpaceMMOBoltActor*> Bolts;

		for (int32 Shot = 0; Shot < 20; ++Shot)
		{
			Bolts.Add(Launch(World, At, ESpaceMMOBoltEnd::Ground));
			Run(World, Bolts.Last(), 0.1);
		}

		int32 Scorched = 0;

		for (ASpaceMMOBoltActor* const Bolt : Bolts)
		{
			Scorched += IsValid(Bolt) && Bolt->GetScorch() != nullptr ? 1 : 0;
		}

		TestEqual(TEXT("At most sixteen scorches"), Scorched, ASpaceMMOBoltActor::MaxScorches);

		for (int32 Shot = 0; Shot < 4; ++Shot)
		{
			TestTrue(*FString::Printf(TEXT("Shot %d's scorch gave way"), Shot),
				!IsValid(Bolts[Shot]) || Bolts[Shot]->GetScorch() == nullptr);
		}

		TestTrue(TEXT("The last shot's scorch is kept"), IsValid(Bolts.Last()) && Bolts.Last()->GetScorch() != nullptr);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSpaceMMOShotEffectsBeamTest,
	"SpaceMMO.ShotEffects.BeamLooks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/*
 * Task 232: the Focused beam as Joe chose it, "ice at full", read off the parts as they are drawn: there at once, as wide
 * as its charge, fading to a thread and gone; orange short of full and ice at full, on the part where the material reads
 * it; and a burst out of the far side of anybody it went through.
 */
bool FSpaceMMOShotEffectsBeamTest::RunTest(const FString& Parameters)
{
	using namespace SpaceMMOShotEffectsTests;

	// The look in one byte: a full charge must come back as exactly one, or the ice never shows on others' screens.
	TestFalse(TEXT("A bolt's look is no beam"), ASpaceMMOBoltActor::IsBeamLook(ASpaceMMOBoltActor::PackLook(false, 1.0)));
	TestTrue(TEXT("A heavy attack's is, even at no charge"), ASpaceMMOBoltActor::IsBeamLook(ASpaceMMOBoltActor::PackLook(true, 0.0)));
	TestEqual(TEXT("A full charge arrives as exactly one"), ASpaceMMOBoltActor::BeamChargeOf(ASpaceMMOBoltActor::PackLook(true, 1.0)), 1.0f);
	TestTrue(TEXT("A half charge as a half"),
		FMath::IsNearlyEqual(ASpaceMMOBoltActor::BeamChargeOf(ASpaceMMOBoltActor::PackLook(true, 0.5)), 0.5f, 0.005f));
	TestTrue(TEXT("Nearly full is not full"), ASpaceMMOBoltActor::BeamChargeOf(ASpaceMMOBoltActor::PackLook(true, 0.99)) < 1.0f);

	FScopedWorld Scoped;
	UWorld& World = *Scoped.World;
	const ASpaceMMOPlanetActor* const Planet = Scoped.Planet();
	const USpaceMMORenderOriginSubsystem* const Origin = World.GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (!TestNotNull(TEXT("The world has its planet"), Planet) || !TestNotNull(TEXT("And a render origin"), Origin))
	{
		return false;
	}

	const FSpot At = Spot(*Planet);
	const FSystemCoordinate Start(At.Ground.Kilometres + (At.Up * 1.5 - At.Across * 30.0) / 1000.0);
	const FVector StartWorld = Origin->ToWorldLocation(Start);
	const FVector EndWorld = Origin->ToWorldLocation(At.Ground);
	const FVector Direction = (EndWorld - StartWorld).GetSafeNormal();
	const double LengthCentimetres = FVector::Dist(StartWorld, EndWorld);

	auto Spawn = [&World]()
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		return World.SpawnActor<ASpaceMMOBoltActor>(Params);
	};

	// The colour on the part itself, where the glow material reads it (SpaceMMOGlow).
	auto ColourOn = [](const UStaticMeshComponent* Part)
	{
		const TArray<float>& Data = Part->GetCustomPrimitiveData().Data;
		const int32 At = SpaceMMO::Glow::ColourIndex;

		return Data.Num() >= At + 4 ? FLinearColor(Data[At], Data[At + 1], Data[At + 2], Data[At + 3]) : FLinearColor::Black;
	};

	auto Across = [](const UStaticMeshComponent* Part) { return Part->GetRelativeScale3D().X * 100.0; };
	auto Along = [](const UStaticMeshComponent* Part) { return Part->GetRelativeScale3D().Z * 100.0; };

	// Half charged, into the ground 30 m off: orange, 13 cm round 3, the whole way at once.
	{
		ASpaceMMOBoltActor* const Beam = Spawn();

		if (!TestNotNull(TEXT("A beam spawns"), Beam))
		{
			return false;
		}

		Beam->LaunchBeam(Start, At.Ground, ESpaceMMOBoltEnd::Ground, At.Up, At.Up, 0.5f, {});

		TestTrue(TEXT("It is there"), Run(World, Beam, 0.005));
		TestTrue(TEXT("It is a beam"), Beam->IsBeam());
		TestTrue(TEXT("It has landed already: a beam does not fly"), Beam->HasLanded());
		TestTrue(TEXT("Its landing flashes at once"), Beam->IsFlashing());
		TestTrue(TEXT("Its glow is drawn"), Beam->GetStreak()->IsVisible());
		TestTrue(TEXT("Its core is drawn"), Beam->GetCore()->IsVisible());

		AddInfo(FString::Printf(TEXT("Half charge: %.1f cm across round a %.1f cm core, %.1f m long of %.1f m; colour %s."),
			Across(Beam->GetStreak()), Across(Beam->GetCore()), Along(Beam->GetStreak()) / 100.0, LengthCentimetres / 100.0,
			*ColourOn(Beam->GetStreak()).ToString()));

		TestTrue(TEXT("The whole way from the muzzle to the end"),
			FMath::IsNearlyEqual(Along(Beam->GetStreak()), LengthCentimetres, 1.0));
		TestTrue(TEXT("Laid along the shot"), FVector::DotProduct(Beam->GetStreak()->GetUpVector(), Direction) > 0.999);
		TestTrue(TEXT("Its middle halfway"),
			FVector::Dist(Beam->GetStreak()->GetComponentLocation(), (StartWorld + EndWorld) * 0.5) < 1.0);
		TestTrue(TEXT("13 cm of glow at half charge"), FMath::IsNearlyEqual(Across(Beam->GetStreak()), 13.0, 0.1));
		TestTrue(TEXT("Round a 3 cm core"), FMath::IsNearlyEqual(Across(Beam->GetCore()), 3.0, 0.1));

		const FLinearColor Glow = ColourOn(Beam->GetStreak());
		TestTrue(*FString::Printf(TEXT("Orange on the part short of full (%s)"), *Glow.ToString()), Glow.R > Glow.G && Glow.G > Glow.B);
		TestTrue(TEXT("Faint at its edge"), Glow.A > 0.2f && Glow.A < 0.4f);
		TestTrue(TEXT("Brighter within, half as wide"), Beam->GetInner()->IsVisible()
			&& FMath::IsNearlyEqual(Across(Beam->GetInner()), 6.5, 0.1) && ColourOn(Beam->GetInner()).A > 0.5f);

		TestTrue(TEXT("Still there at 0.2 s"), Run(World, Beam, 0.2));
		TestTrue(*FString::Printf(TEXT("thinner (%.1f cm)"), Across(Beam->GetStreak())), Across(Beam->GetStreak()) < 10.0);
		TestTrue(TEXT("and fainter"), ColourOn(Beam->GetStreak()).A < 0.15f);

		TestTrue(TEXT("Still there at 0.4 s"), Run(World, Beam, 0.2));
		TestFalse(TEXT("Its core gone"), Beam->GetCore()->IsVisible());
		TestFalse(TEXT("and its inner glow"), Beam->GetInner()->IsVisible());
		TestTrue(TEXT("A thread left"), Beam->GetStreak()->IsVisible() && Across(Beam->GetStreak()) < 2.0);

		TestTrue(TEXT("The scorch keeps it at 0.6 s"), Run(World, Beam, 0.2));
		TestFalse(TEXT("but the beam is gone"), Beam->GetStreak()->IsVisible());
		Beam->Destroy();
	}

	// Full, through somebody 15 m along into somebody at the end: ice, 18 cm round 4, and a burst out of the first.
	{
		ASpaceMMOBoltActor* const Beam = Spawn();

		if (!TestNotNull(TEXT("A full beam spawns"), Beam))
		{
			return false;
		}

		const FSystemCoordinate In((Start.Kilometres + At.Ground.Kilometres) * 0.5);
		const FVector InWorld = Origin->ToWorldLocation(In);

		Beam->LaunchBeam(Start, At.Ground, ESpaceMMOBoltEnd::Somebody, -Direction, At.Up, 1.0f, {In});

		TestTrue(TEXT("It is there"), Run(World, Beam, 0.005));
		TestTrue(TEXT("18 cm of glow at full"), FMath::IsNearlyEqual(Across(Beam->GetStreak()), 18.0, 0.1));
		TestTrue(TEXT("Round a 4 cm core"), FMath::IsNearlyEqual(Across(Beam->GetCore()), 4.0, 0.1));

		const FLinearColor Glow = ColourOn(Beam->GetStreak());
		const FLinearColor Core = ColourOn(Beam->GetCore());
		AddInfo(FString::Printf(TEXT("Full charge: glow %s, core %s."), *Glow.ToString(), *Core.ToString()));
		TestTrue(*FString::Printf(TEXT("Ice on the part at full (%s)"), *Glow.ToString()), Glow.B > Glow.G && Glow.G > Glow.R);
		TestTrue(TEXT("Round a white core, a little cool"), Core.B >= Core.R && Core.R > 5.0f);

		if (TestEqual(TEXT("One exit flash"), Beam->GetExitFlashes().Num(), 1))
		{
			const UStaticMeshComponent* const Exit = Beam->GetExitFlashes()[0];
			const FVector Expected = InWorld + Direction * ASpaceMMOBoltActor::ExitDepthCentimetres;

			TestTrue(TEXT("Flashing"), Exit->IsVisible());
			TestTrue(*FString::Printf(TEXT("A body's depth past where it went in (%.1f cm off)"),
				FVector::Dist(Exit->GetComponentLocation(), Expected)), FVector::Dist(Exit->GetComponentLocation(), Expected) < 1.0);
		}

		TestEqual(TEXT("And its sparks"), Beam->GetExitSparks().Num(), 1);

		const double FlashAcross = Beam->GetFlash()->Bounds.BoxExtent.GetMax() * 2.0;
		TestTrue(*FString::Printf(TEXT("A full charge's landing flash is larger than a bolt's, still under 60 cm (%.1f)"), FlashAcross),
			Beam->GetFlash()->GetRelativeScale3D().X * 100.0 > 0.4 * 30.0 && FlashAcross < 60.0);

		TestTrue(TEXT("Flashes over by 0.3 s"), Run(World, Beam, 0.3));
		TestFalse(TEXT("The landing's"), Beam->IsFlashing());
		TestFalse(TEXT("The exit's"), Beam->GetExitFlashes()[0]->IsVisible());

		TestFalse(TEXT("Gone once the sparks are, nothing left to keep it"), Run(World, Beam, 0.5));
	}

	// Out through somebody into open air: no landing, but the beam and the exit are still drawn, and then it goes.
	{
		ASpaceMMOBoltActor* const Beam = Spawn();
		const FSystemCoordinate In((Start.Kilometres + At.Ground.Kilometres) * 0.5);

		Beam->LaunchBeam(Start, At.Ground, ESpaceMMOBoltEnd::Air, FVector::ZeroVector, At.Up, 1.0f, {In});

		TestTrue(TEXT("Into the air, it is still drawn"), Run(World, Beam, 0.005));
		TestTrue(TEXT("its glow"), Beam->GetStreak()->IsVisible());
		TestFalse(TEXT("with no landing flash"), Beam->IsFlashing());
		TestEqual(TEXT("but the exit"), Beam->GetExitFlashes().Num(), 1);
		TestFalse(TEXT("And gone by a second"), Run(World, Beam, 1.0));
	}

	return true;
}

#endif
