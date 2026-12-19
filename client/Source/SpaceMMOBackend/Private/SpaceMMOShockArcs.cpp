#include "SpaceMMOShockArcs.h"

#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** The engine's plane is 100 units across. */
	constexpr double PlaneUnits = 100.0;

	/** How much longer than its run a strip is, in its own widths, so two meeting at a corner leave no gap. */
	constexpr double StripOverlapWidths = 0.6;
}

USpaceMMOShockArcs::USpaceMMOShockArcs(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));

	// Made by SpaceMMOBuildShotEffects.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Arc(TEXT("/Game/Weapons/LaserRifle/FX/M_ShockArc.M_ShockArc"));

	SetStaticMesh(Plane.Object);
	SetMaterial(0, Arc.Object);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);
	SetMobility(EComponentMobility::Movable);
	SetTranslucentSortPriority(3);
}

double USpaceMMOShockArcs::Chance(const int32 Shape, const int32 Which)
{
	// Hashed, not random: every strip of one arc, and every frame until it jumps, must ask and be told the same.
	const uint32 Hash = HashCombine(GetTypeHash(Shape * 7919 + 17), GetTypeHash(Which * 104729 + 3));

	return static_cast<double>(MurmurFinalize32(Hash) % 10007u) / 10006.0;
}

TArray<FVector> USpaceMMOShockArcs::Corners(const FSpaceMMOShockArc& Arc, const int32 Shape)
{
	const FVector Along = Arc.To - Arc.From;
	const double Length = Along.Size();

	FVector Aside;
	FVector Over;
	Along.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector).FindBestAxisVectors(Aside, Over);

	TArray<FVector> Made;
	Made.Reserve(Pieces + 1);

	for (int32 Index = 0; Index <= Pieces; ++Index)
	{
		const bool bEnd = Index == 0 || Index == Pieces;
		const double Stray = bEnd ? 0.0 : Arc.Jag * Length;

		Made.Add(Arc.From + Along * (static_cast<double>(Index) / Pieces)
			+ Aside * Stray * (Chance(Shape, Index * 2) * 2.0 - 1.0)
			+ Over * Stray * (Chance(Shape, Index * 2 + 1) * 2.0 - 1.0));
	}

	return Made;
}

TArray<FSpaceMMOShockArc> USpaceMMOShockArcs::Star(
	const FVector& Middle, const FVector& Eye, const int32 Count, const double Reach)
{
	FVector Aside;
	FVector Over;
	(Eye - Middle).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector).FindBestAxisVectors(Aside, Over);

	TArray<FSpaceMMOShockArc> Made;

	for (int32 Which = 0; Which < Count; ++Which)
	{
		// Evenly round, each a little off. Where it points does not change as its shape jumps.
		const double Way = 2.0 * UE_DOUBLE_PI * (Which + 0.5 * Chance(Which, 11)) / Count;

		FSpaceMMOShockArc& Arc = Made.AddDefaulted_GetRef();
		Arc.From = Middle;
		Arc.To = Middle + (Aside * FMath::Cos(Way) + Over * FMath::Sin(Way)) * Reach * (0.5 + 0.5 * Chance(Which, 12));
	}

	return Made;
}

bool USpaceMMOShockArcs::EyeOf(const UWorld* World, FVector& OutEye)
{
	const APlayerController* const Viewer = World != nullptr ? World->GetFirstPlayerController() : nullptr;

	if (Viewer == nullptr || !Viewer->IsLocalController())
	{
		return false;
	}

	FRotator Facing;
	Viewer->GetPlayerViewPoint(OutEye, Facing);

	return true;
}

void USpaceMMOShockArcs::Draw(const TArray<FSpaceMMOShockArc>& Arcs, const FVector& Eye, const int32 Shape, const float Strength)
{
	const bool bNothing = Arcs.IsEmpty() || Strength <= 0.0f;

	if (bNothing && ArcsDrawn == 0)
	{
		SetVisibility(false);

		return;
	}

	// Every strip there can be, made once; the ones not wanted are of no size, and where the first arc is, so they do not
	// stretch what is drawn's bounds.
	TArray<FTransform> Strips;
	Strips.Init(FTransform(FQuat::Identity, bNothing ? GetComponentLocation() : Arcs[0].From, FVector::ZeroVector), Pieces * MostArcs);

	ArcsDrawn = bNothing ? 0 : FMath::Min(Arcs.Num(), MostArcs);
	DrawnStrength = Strength;

	for (int32 Which = 0; Which < ArcsDrawn; ++Which)
	{
		TArray<FVector> Points = Corners(Arcs[Which], Shape * MostArcs + Which);

		for (FVector& Point : Points)
		{
			const double Away = FVector::Distance(Point, Eye);

			Point += (Eye - Point).GetSafeNormal() * FMath::Min(TowardEyeCentimetres, Away * 0.5);
		}

		for (int32 Index = 0; Index < Pieces; ++Index)
		{
			const FVector Run = Points[Index + 1] - Points[Index];
			const FVector Middle = (Points[Index] + Points[Index + 1]) * 0.5;
			const FVector ToEye = Eye - Middle;

			if (Run.IsNearlyZero() || ToEye.IsNearlyZero())
			{
				continue;
			}

			const double Width = FMath::Max(Arcs[Which].WidthCentimetres, ToEye.Size() * LeastWidthShare);

			Strips[Which * Pieces + Index] = FTransform(
				FRotationMatrix::MakeFromXZ(Run, ToEye).ToQuat(), Middle,
				FVector((Run.Size() + Width * StripOverlapWidths) / PlaneUnits, Width / PlaneUnits, 1.0));
		}
	}

	if (Look == nullptr && GetMaterial(0) != nullptr)
	{
		Look = UMaterialInstanceDynamic::Create(GetMaterial(0), this);
		SetMaterial(0, Look);
	}

	if (Look != nullptr)
	{
		Look->SetScalarParameterValue(TEXT("Strength"), Strength);
	}

	if (GetInstanceCount() == 0)
	{
		AddInstances(Strips, false, true);
	}
	else
	{
		BatchUpdateInstancesTransforms(0, Strips, true, true, true);
	}

	SetVisibility(!bNothing);
}
