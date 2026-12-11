#include "SpaceMMOSkySubsystem.h"

#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SpaceMMOLog.h"
#include "SpaceMMOPlanet.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMORenderOrigin.h"

namespace
{
	/** On by default since Joe saw it, 11 December (task 212). 0 brings back the black sky and the old light. */
	int32 GSky = 1;

	FAutoConsoleVariableRef CVarSky(
		TEXT("SpaceMMO.Sky"),
		GSky,
		TEXT("1 for air, sun and clouds over the nearest world; 0 for none. Applies immediately."),
		ECVF_Default);

	float GHour = 10.0f;

	FAutoConsoleVariableRef CVarHour(
		TEXT("SpaceMMO.Hour"),
		GHour,
		TEXT("The hour at Borlash, 0 to 24. Applies immediately; needs SpaceMMO.Sky 1."),
		ECVF_Default);

	/** How far the sun's path leans, so that noon is high rather than straight up. */
	constexpr double LeanDegrees = 25.0;

	const TCHAR* const CloudMaterialPath = TEXT("/Game/Sky/M_Clouds.M_Clouds");
}

FVector FSpaceMMOSun::TowardSun(const double Hour)
{
	// Round the Y axis, which is the one that gives both Borlash, at +Z, and the homeworlds' starts, at -X, a day and
	// a night. Round Z the sun would stand still over Borlash.
	const double Turn = FMath::DegreesToRadians((Hour - 12.0) * 15.0);
	const double Lean = FMath::DegreesToRadians(LeanDegrees);

	return FVector(FMath::Sin(Turn) * FMath::Cos(Lean), FMath::Sin(Lean), FMath::Cos(Turn) * FMath::Cos(Lean));
}

double FSpaceMMOSun::Daylight(const FVector& Up, const FVector& TowardSun)
{
	return FMath::SmoothStep(-0.2, 0.25, Up.GetSafeNormal() | TowardSun);
}

bool USpaceMMOSkySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_SERVER
	return false;
#else
	const UWorld* const World = Cast<UWorld>(Outer);

	return Super::ShouldCreateSubsystem(Outer)
		&& !IsRunningDedicatedServer()
		&& World != nullptr
		&& (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
#endif
}

void USpaceMMOSkySubsystem::Raise()
{
#if !UE_SERVER
	UWorld* const World = GetWorld();

	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	Atmosphere = World->SpawnActor<ASkyAtmosphere>(Parameters);
	Clouds = World->SpawnActor<AVolumetricCloud>(Parameters);

	OverBody.Empty();
	OverRevision = INDEX_NONE;

	USkyAtmosphereComponent* const Air = Atmosphere != nullptr ? Atmosphere->GetComponent() : nullptr;

	if (Air == nullptr)
	{
		return;
	}

	Air->TransformMode = ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform;

	// Earth's air is eight kilometres thick on a ball six thousand across. These worlds are twenty, so theirs is thinner
	// and denser in the same proportion as it can be: looking up goes through as much air as on Earth, and so is as blue.
	Air->RayleighExponentialDistribution = 2.5f;
	Air->RayleighScatteringScale = 0.106f;
	Air->MieExponentialDistribution = 0.7f;
	Air->MieScatteringScale = 0.010f;
	Air->MieAbsorptionScale = 0.0012f;
	Air->OtherAbsorptionScale = 0.0f;
	Air->GroundAlbedo = FColor(90, 100, 90);

	// The ground is only ever kilometres off, where real haze needs tens of them to show.
	Air->AerialPespectiveViewDistanceScale = 2.0f;
	Air->MarkRenderStateDirty();

	if (UVolumetricCloudComponent* const Layer = Clouds->FindComponentByClass<UVolumetricCloudComponent>())
	{
		Layer->SetLayerBottomAltitude(1.6f);
		Layer->SetLayerHeight(1.4f);
		Layer->SetTracingMaxDistance(40.0f);

		UMaterialInterface* const Source = LoadObject<UMaterialInterface>(nullptr, CloudMaterialPath);

		CloudMaterial = Source != nullptr ? UMaterialInstanceDynamic::Create(Source, this) : nullptr;

		// Without the material there would be the engine's own clouds, drawn for flat ground: none is better.
		Layer->SetMaterial(CloudMaterial);
	}

	UE_LOG(LogSpaceMMO, Log, TEXT("Sky: raised, clouds %s."), CloudMaterial != nullptr ? TEXT("on") : TEXT("MISSING"));
#endif
}

void USpaceMMOSkySubsystem::Lower()
{
	if (Atmosphere != nullptr)
	{
		Atmosphere->Destroy();
	}

	if (Clouds != nullptr)
	{
		Clouds->Destroy();
	}

	Atmosphere = nullptr;
	Clouds = nullptr;
	CloudMaterial = nullptr;

	UE_LOG(LogSpaceMMO, Log, TEXT("Sky: lowered."));
}

void USpaceMMOSkySubsystem::Tick(const float DeltaTime)
{
	Super::Tick(DeltaTime);

#if !UE_SERVER
	if ((GSky != 0) != IsOn())
	{
		GSky != 0 ? Raise() : Lower();
	}

	const APlayerController* const Viewer = GetWorld()->GetFirstPlayerController();
	const USpaceMMORenderOriginSubsystem* const Origin = GetWorld()->GetSubsystem<USpaceMMORenderOriginSubsystem>();

	if (!IsOn() || Viewer == nullptr || Viewer->PlayerCameraManager == nullptr || Origin == nullptr)
	{
		return;
	}

	Sun = FSpaceMMOSun::TowardSun(GHour);

	FSystemCoordinate Where = Origin->GetRenderOrigin();
	Where.Kilometres += Viewer->PlayerCameraManager->GetCameraLocation() / 100000.0;

	const ASpaceMMOPlanetActor* const Body = ASpaceMMOPlanetActor::NearestTo(GetWorld(), Where);

	if (Body == nullptr)
	{
		return;
	}

	const FPlanetConfig Planet = Body->GetPlanetConfig();

	Daylight = FSpaceMMOSun::Daylight(FPlanetPhysics::UpDirection(Planet, Where), Sun);

	if (Body->BodyKey == OverBody && Origin->GetRevision() == OverRevision)
	{
		return;
	}

	const FVector Centre = Origin->ToWorldLocation(Planet.Centre);

	USkyAtmosphereComponent* const Air = Atmosphere->GetComponent();

	Air->SetBottomRadius(static_cast<float>(Planet.RadiusKilometres));
	Air->SetAtmosphereHeight(static_cast<float>(Planet.AtmosphereHeightKilometres));
	Air->SetMobility(EComponentMobility::Movable);
	Air->SetWorldLocation(Centre);
	Air->MarkRenderStateDirty();

	if (CloudMaterial != nullptr)
	{
		// The clouds are a pattern in space round the planet, which moves in the world's numbers whenever the origin does.
		CloudMaterial->SetVectorParameterValue(TEXT("PlanetCentre"), FLinearColor(Centre));
	}

	if (Body->BodyKey != OverBody)
	{
		UE_LOG(LogSpaceMMO, Log, TEXT("Sky: over '%s'."), *Body->BodyKey);
	}

	OverBody = Body->BodyKey;
	OverRevision = Origin->GetRevision();
#endif
}
