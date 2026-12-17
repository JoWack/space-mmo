#include "SpaceMMODumpRiflePosesCommandlet.h"

#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SpaceMMOAuthoringLog.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMOPlanetActor.h"
#include "SpaceMMOPlanetTerrain.h"
#include "SpaceMMORifle.h"

namespace
{
	constexpr float TickSeconds = 1.0f / 60.0f;

	TArray<TSharedPtr<FJsonValue>> Numbers(std::initializer_list<double> Values)
	{
		TArray<TSharedPtr<FJsonValue>> Out;

		for (const double Value : Values)
		{
			Out.Add(MakeShared<FJsonValueNumber>(Value));
		}

		return Out;
	}

	TSharedRef<FJsonObject> Transform(const FTransform& T)
	{
		const FVector At = T.GetLocation();
		const FQuat Turn = T.GetRotation();
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();

		Out->SetArrayField(TEXT("t"), Numbers({At.X, At.Y, At.Z}));
		Out->SetArrayField(TEXT("q"), Numbers({Turn.X, Turn.Y, Turn.Z, Turn.W}));

		return Out;
	}

	TSharedRef<FJsonObject> Bones(const USkeletalMeshComponent& Mesh, const TFunctionRef<FTransform(int32)> At)
	{
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		const FReferenceSkeleton& Ref = Mesh.GetSkeletalMeshAsset()->GetRefSkeleton();

		for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
		{
			Out->SetObjectField(Ref.GetBoneName(Index).ToString(), Transform(At(Index)));
		}

		return Out;
	}
}

USpaceMMODumpRiflePosesCommandlet::USpaceMMODumpRiflePosesCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USpaceMMODumpRiflePosesCommandlet::Main(const FString& Params)
{
	int32 Race = 0;
	FParse::Value(*Params, TEXT("race="), Race);

	UWorld* const World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SpaceMMODumpRiflePoses"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	const ASpaceMMOPlanetActor* Planet = nullptr;

	for (TActorIterator<ASpaceMMOPlanetActor> It(World); It; ++It)
	{
		Planet = *It;
	}

	ASpaceMMOCharacterPawn* const Pawn = World->SpawnActor<ASpaceMMOCharacterPawn>(ASpaceMMOCharacterPawn::StaticClass(), FTransform::Identity);

	if (Planet == nullptr || Pawn == nullptr)
	{
		UE_LOG(LogSpaceMMOAuthoring, Error, TEXT("Rifle poses: no planet or no body in the test world."));

		return 1;
	}

	// Begun by hand: a world with no game mode begins play for nobody.
	Pawn->DispatchBeginPlay();
	Pawn->SetBodyRace(Race);
	Pawn->ResumeAt(FPlanetTerrain::SurfacePosition(
		Planet->GetPlanetConfig(), Planet->GetTerrainConfig(), FVector(0.3, 1.0, 0.2).GetSafeNormal()));

	USkeletalMeshComponent* const Mesh = Pawn->GetBodyMesh();
	USpaceMMOBodyAnimInstance* const Anim = Mesh != nullptr ? Cast<USpaceMMOBodyAnimInstance>(Mesh->GetAnimInstance()) : nullptr;
	const FSpaceMMOCharacterBody* const Body = ASpaceMMOCharacterPawn::FindBody(Pawn->GetRaceBodies(), Race);

	if (Anim == nullptr || Body == nullptr)
	{
		UE_LOG(LogSpaceMMOAuthoring, Error, TEXT("Rifle poses: race %d has no body, or its blueprint is not the rifle's."), Race);

		return 1;
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("race"), Race);
	Out->SetStringField(TEXT("mesh"), GetPathNameSafe(Mesh->GetSkeletalMeshAsset()));

	{
		const FReferenceSkeleton& Ref = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
		TSharedRef<FJsonObject> Parents = MakeShared<FJsonObject>();

		for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
		{
			const int32 Parent = Ref.GetParentIndex(Index);
			Parents->SetStringField(Ref.GetBoneName(Index).ToString(), Parent == INDEX_NONE ? FString() : Ref.GetBoneName(Parent).ToString());
		}

		Out->SetObjectField(TEXT("parents"), Parents);
		Out->SetObjectField(TEXT("reference"), Bones(*Mesh, [Mesh](const int32 Index)
			{ return FTransform(Mesh->GetSkeletalMeshAsset()->GetComposedRefPoseMatrix(Index)); }));
	}

	// The rifle's placements, as the held weapon hangs it: on spine_05 with this body's offset, and in hand_r.
	FTransform Back = SpaceMMO::Rifle::OnBack();
	Back.AddToTranslation(Body->RifleOnBackOffset);
	Out->SetObjectField(TEXT("rifle_on_back"), Transform(Back));
	Out->SetObjectField(TEXT("rifle_in_hand"), Transform(SpaceMMO::Rifle::InHand()));
	Out->SetStringField(TEXT("back_bone"), SpaceMMO::Rifle::BackBone.ToString());
	Out->SetStringField(TEXT("hand_bone"), SpaceMMO::Rifle::HandBone.ToString());

	TSharedRef<FJsonObject> Poses = MakeShared<FJsonObject>();

	for (const bool bUp : {false, true})
	{
		for (int32 Frame = 0; Frame < 90; ++Frame)
		{
			World->TimeSeconds += TickSeconds;
			World->RealTimeSeconds += TickSeconds;
			Pawn->Tick(TickSeconds);

			// What the held weapon pushes, standing still: up and aimed level, or on the back.
			Anim->RifleAlpha = bUp ? 1.0f : 0.0f;
			Anim->AimPitchInput = static_cast<float>(SpaceMMO::Rifle::AimOffsetInput(0.0));
			Anim->LeftHandAt = Body->RifleLeftHandAt;
			Anim->LeftHandTurn = Body->RifleLeftHandTurn;
			Anim->StrafeAlpha = 0.0f;

			Mesh->TickAnimation(TickSeconds, false);
			Mesh->RefreshBoneTransforms();
		}

		Poses->SetObjectField(bUp ? TEXT("aim") : TEXT("idle"), Bones(*Mesh, [Mesh](const int32 Index)
			{ return Mesh->GetBoneTransform(Index, FTransform::Identity); }));
	}

	Out->SetObjectField(TEXT("poses"), Poses);

	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Out, Writer);

	const FString Path = FPaths::ProjectSavedDir() / TEXT("RiflePoses") / FString::Printf(TEXT("Race%d.json"), Race);
	const bool bSaved = FFileHelper::SaveStringToFile(Text, *Path);

	UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle poses: race %d, %d bones, %s %s."), Race,
		Mesh->GetSkeletalMeshAsset()->GetRefSkeleton().GetNum(), bSaved ? TEXT("written to") : TEXT("NOT written to"),
		*FPaths::ConvertRelativePathToFull(Path));

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);

	return bSaved ? 0 : 1;
}
