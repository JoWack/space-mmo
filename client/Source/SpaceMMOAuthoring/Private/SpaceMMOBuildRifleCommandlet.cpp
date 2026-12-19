#include "SpaceMMOBuildRifleCommandlet.h"

#include "Algo/Find.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_ComponentToLocalSpace.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_LocalToComponentSpace.h"
#include "AnimGraphNode_ModifyBone.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimPose.h"
#include "AnimationBlueprintLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "Animation/Skeleton.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EditorAnimUtils.h"
#include "HAL/FileManager.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "SpaceMMOAuthoringLog.h"
#include "SpaceMMOBodyAnimInstance.h"
#include "SpaceMMOCharacterPawn.h"
#include "SpaceMMORifle.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	const TCHAR* const BodySkeletonPath =
		TEXT("/Game/FreeAnimationLibrary/Demo/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");
	const TCHAR* const TemplateSkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");
	const TCHAR* const HumanPath = TEXT("/Game/Characters/Human/ABP_Human.ABP_Human");
	const TCHAR* const ChildPaths[] = {
		TEXT("/Game/Characters/Martian/ABP_MartianMale.ABP_MartianMale"),
		TEXT("/Game/Characters/SpaceElf/ABP_SpaceElfMale.ABP_SpaceElfMale"),
		TEXT("/Game/Characters/SpaceOrc/ABP_SpaceOrcMale.ABP_SpaceOrcMale"),
	};
	const TCHAR* const RifleFolder = TEXT("/Game/Characters/Shared/Rifle");
	const TCHAR* const TemplateRifle = TEXT("/Game/Characters/Mannequins/Anims/Rifle");

	/**
	 * What is copied, by name: the aiming idle, the recoil, and the aim offset, whose three poses come with it; and
	 * (task 224 piece 1b) the rifle walk and jog in eight directions each, for the legs while the rifle is up.
	 */
	const TCHAR* const Copied[] = {
		TEXT("MF_Rifle_Idle_ADS"), TEXT("MM_Rifle_Fire"), TEXT("AO_Rifle"),
		TEXT("MM_Rifle_Idle_ADS_AO_CC"), TEXT("MM_Rifle_Idle_ADS_AO_CU"), TEXT("MM_Rifle_Idle_ADS_AO_CD"),
		TEXT("MF_Rifle_Walk_Fwd"), TEXT("MF_Rifle_Walk_Fwd_Right"), TEXT("MF_Rifle_Walk_Right"), TEXT("MF_Rifle_Walk_Bwd_Right"),
		TEXT("MF_Rifle_Walk_Bwd"), TEXT("MF_Rifle_Walk_Bwd_Left"), TEXT("MF_Rifle_Walk_Left"), TEXT("MF_Rifle_Walk_Fwd_Left"),
		TEXT("MF_Rifle_Jog_Fwd"), TEXT("MF_Rifle_Jog_Fwd_Right"), TEXT("MF_Rifle_Jog_Right"), TEXT("MF_Rifle_Jog_Bwd_Right"),
		TEXT("MF_Rifle_Jog_Bwd"), TEXT("MF_Rifle_Jog_Bwd_Left"), TEXT("MF_Rifle_Jog_Left"), TEXT("MF_Rifle_Jog_Fwd_Left"),
		// The staggers of somebody shoved (task 231).
		TEXT("MM_HitReact_Front_Hvy_01"), TEXT("MM_HitReact_Back_Med_01"),
	};

	/** The strafe's samples: the eight directions round from ahead, by the clips' names, at their bearing in degrees. */
	struct FStrafeWay
	{
		const TCHAR* Name;
		double Bearing;
	};

	const FStrafeWay StrafeWays[] = {
		{TEXT("Bwd"), -180.0}, {TEXT("Bwd_Left"), -135.0}, {TEXT("Left"), -90.0}, {TEXT("Fwd_Left"), -45.0}, {TEXT("Fwd"), 0.0},
		{TEXT("Fwd_Right"), 45.0}, {TEXT("Right"), 90.0}, {TEXT("Bwd_Right"), 135.0}, {TEXT("Bwd"), 180.0},
	};

	/** The strafe's gaits keep step through this group, by the markers MarkSteps puts on them. */
	const FName StrafeSyncGroup(TEXT("RifleStrafe"));

	/** The steps' sync markers' track, on each walk and jog copy. */
	const FName StepsTrack(TEXT("Steps"));

	/** The ones copied by asking for them; the aim offset's three poses come with it. */
	bool IsCopiedByName(const FString& Name)
	{
		return !Name.Contains(TEXT("_AO_"));
	}

	const FName UpperBodyGroup(TEXT("UpperBody"));

	FString ObjectPath(const FString& Folder, const FString& Name)
	{
		return FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name);
	}

	FString OriginalPath(const FString& Name)
	{
		const FString Folder = Name.Contains(TEXT("AO_")) ? TEXT("/AIM")
			: Name.Contains(TEXT("_Walk_")) ? TEXT("/Walk")
			: Name.Contains(TEXT("_Jog_")) ? TEXT("/Jog")
			: Name.Contains(TEXT("_HitReact_")) ? TEXT("/HitReact")
			: TEXT("");

		return ObjectPath(FString(TemplateRifle) + Folder, Name);
	}

	struct FRun
	{
		FDateTime StartedAt = FDateTime::UtcNow();

		int32 Problems = 0;

		/** The strafe legs' gaits, once BuildGait has them (task 224 piece 1b). */
		UBlendSpace* Walk = nullptr;
		UBlendSpace* Jog = nullptr;

		void Fail(const FString& What)
		{
			++Problems;
			UE_LOG(LogSpaceMMOAuthoring, Error, TEXT("Rifle: %s"), *What);
		}

		/** Saves the asset's package and checks the file on disk was written by this run (task 177's lesson). */
		bool Save(UObject* Asset)
		{
			UPackage* const Package = Asset->GetOutermost();
			Package->MarkPackageDirty();

			const FString Filename =
				FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());

			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.Error = GWarn;

			if (!UPackage::SavePackage(Package, Asset, *Filename, Args))
			{
				Fail(FString::Printf(TEXT("could not save %s."), *Filename));

				return false;
			}

			if (IFileManager::Get().GetTimeStamp(*Filename) < StartedAt - FTimespan::FromSeconds(2.0))
			{
				Fail(FString::Printf(TEXT("%s was not written by this run: is an editor holding it?"), *Filename));

				return false;
			}

			return true;
		}

		/** Step 1: Epic's clips onto the bodies' skeleton. */
		void CopyClips(USkeleton* Body, USkeleton* Template)
		{
			bool bAllThere = true;

			for (const TCHAR* const Name : Copied)
			{
				const UAnimationAsset* const Copy = LoadObject<UAnimationAsset>(nullptr, *ObjectPath(RifleFolder, Name));

				bAllThere &= Copy != nullptr && Copy->GetSkeleton() == Body;
			}

			if (bAllThere)
			{
				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the clips are already on the bodies' skeleton."));
			}
			else
			{
				TArray<TWeakObjectPtr<UObject>> Assets;

				// Only what is missing: a clip copied before is left as it is, rather than copied again beside itself.
				for (const TCHAR* const Name : Copied)
				{
					const UAnimationAsset* const Copy = LoadObject<UAnimationAsset>(nullptr, *ObjectPath(RifleFolder, Name));

					if (!IsCopiedByName(Name) || (Copy != nullptr && Copy->GetSkeleton() == Body))
					{
						continue;
					}

					if (UObject* const Original = LoadObject<UObject>(nullptr, *OriginalPath(Name)))
					{
						Assets.Add(Original);
					}
					else
					{
						Fail(FString::Printf(TEXT("no %s."), *OriginalPath(Name)));
					}
				}

				EditorAnimUtils::FNameDuplicationRule Rule;
				Rule.FolderPath = RifleFolder;

				// bRetargetReferredAssets: the aim offset's poses come too, and the copy points at the copies.
				EditorAnimUtils::RetargetAnimations(Template, Body, Assets, true, &Rule, false);
			}

			for (const TCHAR* const Name : Copied)
			{
				UAnimationAsset* const Copy = LoadObject<UAnimationAsset>(nullptr, *ObjectPath(RifleFolder, Name));
				const UAnimationAsset* const Original = LoadObject<UAnimationAsset>(nullptr, *OriginalPath(Name));

				if (Copy == nullptr || Original == nullptr)
				{
					Fail(FString::Printf(TEXT("%s was not copied."), Name));

					continue;
				}

				if (Copy->GetSkeleton() != Body)
				{
					Fail(FString::Printf(TEXT("%s is on %s, not the bodies' skeleton."), Name, *GetNameSafe(Copy->GetSkeleton())));
				}

				if (!FMath::IsNearlyEqual(Copy->GetPlayLength(), Original->GetPlayLength(), 0.001f))
				{
					Fail(FString::Printf(TEXT("%s is %.3f s, its original %.3f."), Name, Copy->GetPlayLength(), Original->GetPlayLength()));
				}

				if (UAnimSequence* const Sequence = Cast<UAnimSequence>(Copy))
				{
					Sequence->bForceRootLock = true;
					Sequence->bEnableRootMotion = false;
				}

				// The aim offset's samples must be the copies, or it plays the template skeleton's poses.
				if (const UBlendSpace* const Space = Cast<UBlendSpace>(Copy))
				{
					for (const FBlendSample& Sample : Space->GetBlendSamples())
					{
						if (Sample.Animation == nullptr || Sample.Animation->GetSkeleton() != Body)
						{
							Fail(FString::Printf(TEXT("%s has a sample %s not on the bodies' skeleton."), Name, *GetNameSafe(Sample.Animation)));
						}
					}
				}

				Save(Copy);

				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: %s, %.3f s, on %s."), Name, Copy->GetPlayLength(),
					*GetNameSafe(Copy->GetSkeleton()));
			}
		}

		/** Step 2: the slot, in a group of its own, so a recoil and a dodge never stop each other. */
		void RegisterSlot(USkeleton* Body)
		{
			const FName Slot = USpaceMMOBodyAnimInstance::RifleSlot;

			if (Body->ContainsSlotName(Slot) && Body->GetSlotGroupName(Slot) == UpperBodyGroup)
			{
				return;
			}

			Body->Modify();
			Body->AddSlotGroupName(UpperBodyGroup);
			Body->RegisterSlotNode(Slot);
			Body->SetSlotGroupName(Slot, UpperBodyGroup);
			Save(Body);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: slot %s registered in group %s."), *Slot.ToString(),
				*UpperBodyGroup.ToString());
		}

		bool Compile(UBlueprint* Blueprint)
		{
			FCompilerResultsLog Results;

			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &Results);

			for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
			{
				if (Message->GetSeverity() == EMessageSeverity::Error || Message->GetSeverity() == EMessageSeverity::Warning)
				{
					UE_LOG(LogSpaceMMOAuthoring, Warning, TEXT("Rifle: %s says: %s"), *Blueprint->GetName(), *Message->ToText().ToString());
				}
			}

			if (Blueprint->Status == BS_Error)
			{
				Fail(FString::Printf(TEXT("%s did not compile."), *Blueprint->GetName()));

				return false;
			}

			return true;
		}

		/** Step 3: the parent whose values the graph reads. */
		void Reparent(UAnimBlueprint* Human)
		{
			UClass* const Wanted = USpaceMMOBodyAnimInstance::StaticClass();

			if (Human->ParentClass == Wanted)
			{
				return;
			}

			if (Human->ParentClass != UAnimInstance::StaticClass())
			{
				Fail(FString::Printf(TEXT("%s's parent is %s; expected AnimInstance, and will not replace anything else."),
					*Human->GetName(), *GetNameSafe(Human->ParentClass)));

				return;
			}

			Human->Modify();
			Human->ParentClass = Wanted;
			FBlueprintEditorUtils::RefreshAllNodes(Human);
			Compile(Human);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: %s now derives from %s."), *Human->GetName(), *Wanted->GetName());
		}

		static UEdGraph* AnimGraphOf(UAnimBlueprint* Blueprint)
		{
			for (UEdGraph* const Graph : Blueprint->FunctionGraphs)
			{
				if (Graph != nullptr && Graph->GetFName() == TEXT("AnimGraph"))
				{
					return Graph;
				}
			}

			return nullptr;
		}

		static UEdGraphPin* Out(UEdGraphNode* Node)
		{
			for (UEdGraphPin* const Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Output)
				{
					return Pin;
				}
			}

			return nullptr;
		}

		static UEdGraphPin* In(UEdGraphNode* Node, const TCHAR* Name)
		{
			UEdGraphPin* const Pin = Node->FindPin(Name, EGPD_Input);

			return Pin;
		}

		void Link(UEdGraph* Graph, UEdGraphPin* From, UEdGraphPin* To, const TCHAR* What)
		{
			if (From == nullptr || To == nullptr || !Graph->GetSchema()->TryCreateConnection(From, To))
			{
				Fail(FString::Printf(TEXT("could not wire %s (%s to %s)."), What, From != nullptr ? *From->PinName.ToString() : TEXT("nothing"),
					To != nullptr ? *To->PinName.ToString() : TEXT("nothing")));
			}
		}

		/**
		 * Everything the left hand's IK is set to, on a new node or one built before. Returns whether anything changed.
		 * Stretching up to 8%: the human body's arm stopped 3 cm short of the fore-grip, which on a 55 cm arm is 5.5%.
		 */
		static bool ConfigureLeftHand(UAnimGraphNode_TwoBoneIK& IK)
		{
			FAnimNode_TwoBoneIK Wanted = IK.Node;
			Wanted.IKBone.BoneName = TEXT("hand_l");
			Wanted.EffectorLocationSpace = BCS_BoneSpace;
			Wanted.EffectorTarget = FBoneSocketTarget(SpaceMMO::Rifle::HandBone);
			Wanted.EffectorLocation = SpaceMMO::Rifle::LeftHandInHand();
			// The elbow's own position as the pole: the arm bends the way the clip bends it.
			Wanted.JointTargetLocationSpace = BCS_BoneSpace;
			Wanted.JointTarget = FBoneSocketTarget(TEXT("lowerarm_l"));
			Wanted.JointTargetLocation = FVector::ZeroVector;
			Wanted.bAllowStretching = true;
			Wanted.StartStretchRatio = 1.0;
			Wanted.MaxStretchScale = 1.08;
			// Task 225: the hand takes the right hand's turn, and the ModifyBone after this one turns it from there by
			// the body's LeftHandTurn. Keeping the clip's own turn left each body's hand at its own angle to the rifle.
			Wanted.bTakeRotationFromEffectorSpace = true;
			Wanted.bMaintainEffectorRelRot = false;

			const bool bChanged = Wanted.IKBone.BoneName != IK.Node.IKBone.BoneName
				|| !Wanted.EffectorLocation.Equals(IK.Node.EffectorLocation, 0.001)
				|| Wanted.EffectorTarget.BoneReference.BoneName != IK.Node.EffectorTarget.BoneReference.BoneName
				|| Wanted.bAllowStretching != IK.Node.bAllowStretching || Wanted.MaxStretchScale != IK.Node.MaxStretchScale
				|| Wanted.StartStretchRatio != IK.Node.StartStretchRatio || IK.Node.bMaintainEffectorRelRot
				|| !IK.Node.bTakeRotationFromEffectorSpace
				|| IK.Node.EffectorLocationSpace != BCS_BoneSpace || IK.Node.JointTargetLocationSpace != BCS_BoneSpace;

			if (bChanged)
			{
				IK.Modify();
				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the left hand's IK is set: target %s in %s's space, stretching to %.2f."),
					*Wanted.EffectorLocation.ToCompactString(), *SpaceMMO::Rifle::HandBone.ToString(), Wanted.MaxStretchScale);
				IK.Node = Wanted;
			}

			return bChanged;
		}

		UK2Node_VariableGet* Get(UEdGraph* Graph, const FName Variable, const int32 X, const int32 Y)
		{
			FGraphNodeCreator<UK2Node_VariableGet> Creator(*Graph);
			UK2Node_VariableGet* const Node = Creator.CreateNode();
			Node->VariableReference.SetSelfMember(Variable);
			Node->NodePosX = X;
			Node->NodePosY = Y;
			Creator.Finalize();

			return Node;
		}

		/**
		 * Task 225: the left hand where this body's LeftHandAt says, turned by its LeftHandTurn, both in the right hand's
		 * space. The IK's effector becomes a pin read from the instance, and a ModifyBone after the IK turns hand_l in
		 * its own space by LeftHandTurn, from the right hand's turn the IK gave it. On a chain built before, it is fitted
		 * in place; run twice, it changes nothing.
		 */
		void FitLeftHand(UAnimBlueprint* Human, UEdGraph* Graph)
		{
			UAnimGraphNode_TwoBoneIK* IK = nullptr;

			for (UEdGraphNode* const Node : Graph->Nodes)
			{
				IK = IK != nullptr ? IK : Cast<UAnimGraphNode_TwoBoneIK>(Node);
			}

			if (IK == nullptr)
			{
				Fail(TEXT("no left-hand IK to fit."));

				return;
			}

			Human->Modify();
			Graph->Modify();
			IK->Modify();

			for (int32 Index = 0; Index < IK->ShowPinForProperties.Num(); ++Index)
			{
				if (IK->ShowPinForProperties[Index].PropertyName == TEXT("EffectorLocation"))
				{
					IK->SetPinVisibility(true, Index);
				}
			}

			UEdGraphPin* const Effector = IK->FindPin(TEXT("EffectorLocation"), EGPD_Input);

			if (Effector != nullptr && Effector->LinkedTo.Num() == 0)
			{
				Link(Graph, Out(Get(Graph, TEXT("LeftHandAt"), IK->NodePosX - 250, IK->NodePosY + 300)), Effector,
					TEXT("LeftHandAt to the IK's effector"));
			}
			else if (Effector == nullptr)
			{
				Fail(TEXT("the IK shows no EffectorLocation pin."));
			}

			UEdGraphPin* const IKOut = Out(IK);
			UEdGraphNode* const After = IKOut != nullptr && IKOut->LinkedTo.Num() == 1 ? IKOut->LinkedTo[0]->GetOwningNode() : nullptr;

			if (Cast<UAnimGraphNode_ModifyBone>(After) != nullptr)
			{
				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the left hand's turn is in already."));

				return;
			}

			if (Cast<UAnimGraphNode_ComponentToLocalSpace>(After) == nullptr)
			{
				Fail(TEXT("the left-hand IK does not lead to local space, where the turn goes between."));

				return;
			}

			FGraphNodeCreator<UAnimGraphNode_ModifyBone> MakeTurn(*Graph);
			UAnimGraphNode_ModifyBone* const Turn = MakeTurn.CreateNode();
			Turn->Node.BoneToModify.BoneName = TEXT("hand_l");
			Turn->Node.TranslationMode = BMM_Ignore;
			Turn->Node.ScaleMode = BMM_Ignore;
			Turn->Node.RotationMode = BMM_Additive;
			Turn->Node.RotationSpace = BCS_BoneSpace;
			Turn->NodePosX = IK->NodePosX + 150;
			Turn->NodePosY = IK->NodePosY + 200;
			MakeTurn.Finalize();

			UEdGraphPin* const ToLocalIn = IKOut->LinkedTo[0];
			IKOut->BreakAllPinLinks();

			Link(Graph, IKOut, In(Turn, TEXT("ComponentPose")), TEXT("IK to the left hand's turn"));
			Link(Graph, Out(Turn), ToLocalIn, TEXT("the left hand's turn to local space"));
			Link(Graph, Out(Get(Graph, TEXT("LeftHandTurn"), Turn->NodePosX - 250, Turn->NodePosY + 250)), In(Turn, TEXT("Rotation")),
				TEXT("LeftHandTurn to the turn"));
			Link(Graph, Out(Get(Graph, TEXT("RifleAlpha"), Turn->NodePosX - 250, Turn->NodePosY + 350)), In(Turn, TEXT("Alpha")),
				TEXT("RifleAlpha to the turn"));

			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Human);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the left hand now goes to LeftHandAt, turned by LeftHandTurn."));
		}

		/**
		 * When each foot comes down in Sequence, on the Humanoid man's body, 120 frames a second: where the ball of the foot,
		 * read along the way the clip carries the body (Bearing, clockwise from ahead), stops swinging that way and starts
		 * going back under it with the ground, past half the clip's speed each way. Named L and R. By height it could not
		 * be done: a backward step lands on the toe and the ball lifts again before the heel does, one step read as two.
		 * Epic's own markers put the walks' at the plant and the jogs' a quarter of a stride later, and four of the jogs
		 * had none; a blend space syncing a walk with a jog by them would mix one leg's plant with the other's push-off.
		 */
		TArray<FAnimSyncMarker> Contacts(const UAnimSequence& Sequence, USkeletalMesh* Humanoid, const double Bearing) const
		{
			constexpr double Rate = 120.0;
			const int32 Frames = FMath::Max(2, FMath::FloorToInt32(Sequence.GetPlayLength() * Rate));
			TArray<double> Left;
			TArray<double> Right;

			// The body's own space: ahead is +Y, and its right -X.
			const double Radians = FMath::DegreesToRadians(Bearing);
			const FVector Along(-FMath::Sin(Radians), FMath::Cos(Radians), 0.0);

			FAnimPoseEvaluationOptions Options;
			Options.OptionalSkeletalMesh = Humanoid;
			Options.bEvaluateCurves = false;

			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				FAnimPose Pose;
				UAnimPoseExtensions::GetAnimPoseAtTime(&Sequence, Frame / Rate, Options, Pose);
				// From the root, as the game plays these with the root locked: the clips carry it forward, and read with it a
				// planted foot stood still while the swinging one went on, and both jumped back at the loop.
				const FVector Root = UAnimPoseExtensions::GetBonePose(Pose, TEXT("root"), EAnimPoseSpaces::World).GetLocation();
				Left.Add(FVector::DotProduct(UAnimPoseExtensions::GetBonePose(Pose, TEXT("ball_l"), EAnimPoseSpaces::World).GetLocation() - Root, Along));
				Right.Add(FVector::DotProduct(UAnimPoseExtensions::GetBonePose(Pose, TEXT("ball_r"), EAnimPoseSpaces::World).GetLocation() - Root, Along));
			}

			TArray<FAnimSyncMarker> Out;

			for (const TPair<const TArray<double>*, FName> Foot : {TPair<const TArray<double>*, FName>(&Left, TEXT("L")),
					 TPair<const TArray<double>*, FName>(&Right, TEXT("R"))})
			{
				const TArray<double>& At = *Foot.Key;
				TArray<double> Speed;

				for (int32 Frame = 0; Frame < Frames; ++Frame)
				{
					// A loop: the frame before the first is the last.
					Speed.Add((At[(Frame + 1) % Frames] - At[(Frame + Frames - 1) % Frames]) * Rate * 0.5);
				}

				// The clip's speed, near enough: a planted foot goes back at it, and a swinging one forward faster.
				TArray<double> Sizes;

				for (const double Each : Speed)
				{
					Sizes.Add(FMath::Abs(Each));
				}

				Sizes.Sort();

				const double Half = 0.5 * Sizes[Sizes.Num() / 2];
				const int32 Swinging = Speed.IndexOfByPredicate([Half](const double V) { return V > Half; });

				// Once round the loop from a frame mid-swing, so the first landing is seen whole.
				bool bDown = false;

				for (int32 Step = 0; Swinging != INDEX_NONE && Step < Frames; ++Step)
				{
					const int32 Frame = (Swinging + Step) % Frames;

					if (!bDown && Speed[Frame] < -Half)
					{
						bDown = true;

						FAnimSyncMarker Marker;
						Marker.MarkerName = Foot.Value;
						Marker.Time = static_cast<float>(Frame / Rate);
						Marker.TrackIndex = 0;
						Out.Add(Marker);
					}
					else if (bDown && Speed[Frame] > Half)
					{
						bDown = false;
					}
				}
			}

			Out.Sort([](const FAnimSyncMarker& A, const FAnimSyncMarker& B) { return A.Time < B.Time; });

			return Out;
		}

		/** Each walk and jog copy's sync markers, where its feet come down (Contacts). Run twice, it changes nothing. */
		void MarkSteps()
		{
			const TArray<FSpaceMMOCharacterBody>& Bodies = GetDefault<ASpaceMMOCharacterPawn>()->GetRaceBodies();
			const FSpaceMMOCharacterBody* const Humanoid = ASpaceMMOCharacterPawn::FindBody(Bodies, 0);
			USkeletalMesh* const Mesh = Humanoid != nullptr ? Cast<USkeletalMesh>(Humanoid->Mesh.TryLoad()) : nullptr;

			if (Mesh == nullptr)
			{
				Fail(TEXT("no Humanoid body in DefaultGame.ini's RaceBodies to measure the steps on."));

				return;
			}

			for (const TCHAR* const Name : Copied)
			{
				if (!FString(Name).Contains(TEXT("_Walk_")) && !FString(Name).Contains(TEXT("_Jog_")))
				{
					continue;
				}

				UAnimSequence* const Sequence = LoadObject<UAnimSequence>(nullptr, *ObjectPath(RifleFolder, Name));

				if (Sequence == nullptr)
				{
					Fail(FString::Printf(TEXT("no copy of %s to mark."), Name));

					continue;
				}

				const FString Way = FString(Name).RightChop(FString(Name).Contains(TEXT("_Walk_")) ? 14 : 13);
				const FStrafeWay* const Bearing = Algo::FindByPredicate(StrafeWays, [&Way](const FStrafeWay& W) { return Way == W.Name; });

				if (Bearing == nullptr)
				{
					Fail(FString::Printf(TEXT("%s names no direction the strafe knows."), Name));

					continue;
				}

				const TArray<FAnimSyncMarker> Wanted = Contacts(*Sequence, Mesh, Bearing->Bearing);
				FString Listed;

				for (const FAnimSyncMarker& Marker : Wanted)
				{
					Listed += FString::Printf(TEXT(" %s@%.3f"), *Marker.MarkerName.ToString(), Marker.Time);
				}

				const int32 Lefts = Wanted.FilterByPredicate([](const FAnimSyncMarker& M) { return M.MarkerName == TEXT("L"); }).Num();

				bool bAlternate = true;

				for (int32 Index = 1; Index < Wanted.Num(); ++Index)
				{
					bAlternate &= Wanted[Index].MarkerName != Wanted[Index - 1].MarkerName
						&& Wanted[Index].Time - Wanted[Index - 1].Time > 0.1f;
				}

				if (Lefts < 1 || Lefts != Wanted.Num() - Lefts || !bAlternate)
				{
					Fail(FString::Printf(TEXT("%s's feet come down unevenly:%s."), Name, *Listed));

					continue;
				}

				bool bSame = Sequence->AuthoredSyncMarkers.Num() == Wanted.Num();

				for (int32 Index = 0; bSame && Index < Wanted.Num(); ++Index)
				{
					bSame = Sequence->AuthoredSyncMarkers[Index].MarkerName == Wanted[Index].MarkerName
						&& FMath::IsNearlyEqual(Sequence->AuthoredSyncMarkers[Index].Time, Wanted[Index].Time, 0.001f);
				}

				if (bSame)
				{
					continue;
				}

				Sequence->Modify();
				UAnimationBlueprintLibrary::RemoveAllAnimationSyncMarkers(Sequence);

				if (!UAnimationBlueprintLibrary::IsValidAnimNotifyTrackName(Sequence, StepsTrack))
				{
					UAnimationBlueprintLibrary::AddAnimationNotifyTrack(Sequence, StepsTrack);
				}

				for (const FAnimSyncMarker& Marker : Wanted)
				{
					UAnimationBlueprintLibrary::AddAnimationSyncMarker(Sequence, Marker.MarkerName, Marker.Time, StepsTrack);
				}

				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: %s's feet come down at%s."), Name, *Listed);
				Save(Sequence);
			}
		}

		/**
		 * One gait's legs by direction: its clip for each of the eight directions round from ahead, -180 to 180 and wrapping,
		 * on the bodies' skeleton. Played at the rate matching the body's speed (SpaceMMO::Rifle::StrafeRate), so it has no
		 * speed axis. Rebuilt only if anything differs.
		 */
		UBlendSpace* BuildGait(USkeleton* Body, const TCHAR* const ObjectPathName, const TCHAR* const Gait)
		{
			const FString PackageName = FPackageName::ObjectPathToPackageName(FString(ObjectPathName));
			const FString AssetName = FPackageName::GetShortName(PackageName);
			UBlendSpace1D* Space = LoadObject<UBlendSpace1D>(nullptr, ObjectPathName, nullptr, LOAD_NoWarn);

			TArray<TPair<UAnimSequence*, FVector>> Wanted;

			for (const FStrafeWay& Way : StrafeWays)
			{
				const FString Name = FString::Printf(TEXT("MF_Rifle_%s_%s"), Gait, Way.Name);
				Wanted.Add({LoadObject<UAnimSequence>(nullptr, *ObjectPath(RifleFolder, Name)), FVector(Way.Bearing, 0.0, 0.0)});

				if (Wanted.Last().Key == nullptr || Wanted.Last().Key->GetSkeleton() != Body)
				{
					Fail(FString::Printf(TEXT("%s has no clip on the bodies' skeleton."), *Name));

					return nullptr;
				}
			}

			FBlendParameter Direction;
			Direction.DisplayName = TEXT("Direction");
			Direction.Min = -180.0f;
			Direction.Max = 180.0f;
			Direction.GridNum = 8;
			Direction.bSnapToGrid = true;
			Direction.bWrapInput = true;

			FStructProperty* const Axes = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters"));

			if (Axes == nullptr)
			{
				Fail(TEXT("UBlendSpace has no BlendParameters to set."));

				return nullptr;
			}

			if (Space != nullptr)
			{
				const FBlendParameter& Has = *Axes->ContainerPtrToValuePtr<FBlendParameter>(Space, 0);
				bool bSame = Space->GetSkeleton() == Body && Space->GetNumberOfBlendSamples() == Wanted.Num()
					&& Has.DisplayName == Direction.DisplayName && Has.Min == Direction.Min && Has.Max == Direction.Max
					&& Has.GridNum == Direction.GridNum && Has.bWrapInput == Direction.bWrapInput;

				for (int32 Index = 0; bSame && Index < Wanted.Num(); ++Index)
				{
					bSame = Space->GetBlendSample(Index).Animation == Wanted[Index].Key
						&& Space->GetBlendSample(Index).SampleValue.Equals(Wanted[Index].Value, 0.01);
				}

				if (bSame)
				{
					UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: %s is built already."), *AssetName);

					return Space;
				}
			}
			else
			{
				UPackage* const Package = CreatePackage(*PackageName);
				Space = NewObject<UBlendSpace1D>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
				Space->SetSkeleton(Body);
				FAssetRegistryModule::AssetCreated(Space);
			}

			Space->Modify();
			Space->SetSkeleton(Body);
			*Axes->ContainerPtrToValuePtr<FBlendParameter>(Space, 0) = Direction;

			while (Space->GetNumberOfBlendSamples() > 0)
			{
				Space->DeleteSample(Space->GetNumberOfBlendSamples() - 1);
			}

			for (const TPair<UAnimSequence*, FVector>& Sample : Wanted)
			{
				if (Space->AddSample(Sample.Key, Sample.Value) == INDEX_NONE)
				{
					Fail(FString::Printf(TEXT("could not add %s at %s to %s."), *Sample.Key->GetName(), *Sample.Value.ToCompactString(), *AssetName));
				}
			}

			Space->ResampleData();
			Space->PostEditChange();

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: %s has %d samples, the %s by direction."), *AssetName,
				Space->GetNumberOfBlendSamples(), Gait);

			return Save(Space) ? Space : nullptr;
		}

		/** A blend space player for one gait: by StrafeDirection, at Rate, in the strafe's sync group so the gaits keep step. */
		UAnimGraphNode_BlendSpacePlayer* GaitPlayer(UEdGraph* Graph, UBlendSpace* Space, const TCHAR* const Rate, const int32 X, const int32 Y)
		{
			FGraphNodeCreator<UAnimGraphNode_BlendSpacePlayer> Make(*Graph);
			UAnimGraphNode_BlendSpacePlayer* const Player = Make.CreateNode();
			Player->NodePosX = X;
			Player->NodePosY = Y;
			Player->Node.SetGroupName(StrafeSyncGroup);
			Player->Node.SetGroupMethod(EAnimSyncMethod::SyncGroup);
			Make.Finalize();
			Player->SetAnimationAsset(Space);

			for (int32 Index = 0; Index < Player->ShowPinForProperties.Num(); ++Index)
			{
				if (Player->ShowPinForProperties[Index].PropertyName == TEXT("PlayRate"))
				{
					Player->SetPinVisibility(true, Index);
				}
			}

			Link(Graph, Out(Get(Graph, TEXT("StrafeDirection"), X - 250, Y)), In(Player, TEXT("X")), TEXT("StrafeDirection to a gait"));
			Link(Graph, Out(Get(Graph, Rate, X - 250, Y + 100)), In(Player, TEXT("PlayRate")), TEXT("a gait's rate to its player"));

			return Player;
		}

		/**
		 * Task 224 piece 1b: the legs under the rifle. Between the locomotion and the rifle's upper-body blend, a two-way blend
		 * to the strafe by StrafeAlpha; the strafe a two-way blend of the walk and the jog by StrafeGait, each by
		 * StrafeDirection at its own rate. Built before, it stays.
		 */
		void FitStrafe(UAnimBlueprint* Human, UEdGraph* Graph)
		{
			UAnimGraphNode_LayeredBoneBlend* Layered = nullptr;

			for (UEdGraphNode* const Node : Graph->Nodes)
			{
				Layered = Layered != nullptr ? Layered : Cast<UAnimGraphNode_LayeredBoneBlend>(Node);
			}

			UEdGraphPin* const Base = Layered != nullptr ? In(Layered, TEXT("BasePose")) : nullptr;

			if (Base == nullptr || Base->LinkedTo.Num() != 1)
			{
				Fail(TEXT("the rifle's upper-body blend has no single base pose to put the strafe under."));

				return;
			}

			if (Cast<UAnimGraphNode_TwoWayBlend>(Base->LinkedTo[0]->GetOwningNode()) != nullptr)
			{
				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the strafe legs are in already."));

				return;
			}

			if (Walk == nullptr || Jog == nullptr)
			{
				Fail(TEXT("no walk or jog blend space to play."));

				return;
			}

			Human->Modify();
			Graph->Modify();

			UEdGraphPin* const Locomotion = Base->LinkedTo[0];
			const int32 X = Layered->NodePosX;
			const int32 Y = Layered->NodePosY;

			Base->BreakAllPinLinks();

			UAnimGraphNode_BlendSpacePlayer* const WalkPlayer = GaitPlayer(Graph, Walk, TEXT("StrafeWalkRate"), X - 900, Y - 450);
			UAnimGraphNode_BlendSpacePlayer* const JogPlayer = GaitPlayer(Graph, Jog, TEXT("StrafeJogRate"), X - 900, Y - 250);

			FGraphNodeCreator<UAnimGraphNode_TwoWayBlend> MakeGait(*Graph);
			UAnimGraphNode_TwoWayBlend* const Gait = MakeGait.CreateNode();
			Gait->NodePosX = X - 550;
			Gait->NodePosY = Y - 350;
			MakeGait.Finalize();

			FGraphNodeCreator<UAnimGraphNode_TwoWayBlend> MakeBlend(*Graph);
			UAnimGraphNode_TwoWayBlend* const Blend = MakeBlend.CreateNode();
			Blend->NodePosX = X - 250;
			Blend->NodePosY = Y - 100;
			MakeBlend.Finalize();

			Link(Graph, Out(WalkPlayer), In(Gait, TEXT("A")), TEXT("the walk to the gaits' blend"));
			Link(Graph, Out(JogPlayer), In(Gait, TEXT("B")), TEXT("the jog to the gaits' blend"));
			Link(Graph, Out(Get(Graph, TEXT("StrafeGait"), X - 750, Y - 150)), In(Gait, TEXT("Alpha")), TEXT("StrafeGait to the gaits' blend"));
			Link(Graph, Locomotion, In(Blend, TEXT("A")), TEXT("locomotion to the strafe's blend"));
			Link(Graph, Out(Gait), In(Blend, TEXT("B")), TEXT("the strafe to its blend"));
			Link(Graph, Out(Get(Graph, TEXT("StrafeAlpha"), X - 450, Y + 50)), In(Blend, TEXT("Alpha")), TEXT("StrafeAlpha to the blend"));
			Link(Graph, Out(Blend), Base, TEXT("the strafe's blend to the rifle's base pose"));

			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Human);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: the strafe legs are in, under the rifle's upper body."));
		}

		/** Step 4: the rifle chain, between the locomotion and the dodge slot. */
		void BuildChain(UAnimBlueprint* Human)
		{
			UEdGraph* const Graph = AnimGraphOf(Human);
			UAnimGraphNode_Root* Root = nullptr;

			for (UEdGraphNode* const Node : Graph != nullptr ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
			{
				Root = Root != nullptr ? Root : Cast<UAnimGraphNode_Root>(Node);
			}

			UEdGraphPin* const Result = Root != nullptr ? Root->FindPin(TEXT("Result")) : nullptr;
			UAnimGraphNode_Slot* const Dodge = Result != nullptr && Result->LinkedTo.Num() == 1
				? Cast<UAnimGraphNode_Slot>(Result->LinkedTo[0]->GetOwningNode())
				: nullptr;
			UEdGraphPin* const DodgeIn = Dodge != nullptr ? Dodge->FindPin(TEXT("Source")) : nullptr;

			if (DodgeIn == nullptr || DodgeIn->LinkedTo.Num() != 1)
			{
				Fail(TEXT("ABP_Human's output is not locomotion through the dodge slot, as SpaceMMOImportClips left it."));

				return;
			}

			if (Cast<UAnimGraphNode_ComponentToLocalSpace>(DodgeIn->LinkedTo[0]->GetOwningNode()) != nullptr)
			{
				// Built before: the chain stays, but the left hand's target is the constant's, which may have been
				// measured again since. Left as it was, a re-solved grip would be held by a hand in the old place.
				for (UEdGraphNode* const Node : Graph->Nodes)
				{
					if (UAnimGraphNode_TwoBoneIK* const IK = Cast<UAnimGraphNode_TwoBoneIK>(Node); IK != nullptr && ConfigureLeftHand(*IK))
					{
						Human->Modify();
						FBlueprintEditorUtils::MarkBlueprintAsModified(Human);
					}
				}

				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: ABP_Human already has its rifle chain."));
				FitLeftHand(Human, Graph);
				FitStrafe(Human, Graph);

				return;
			}

			UAnimSequenceBase* const Idle = LoadObject<UAnimSequenceBase>(nullptr, *ObjectPath(RifleFolder, TEXT("MF_Rifle_Idle_ADS")));
			UBlendSpace* const Aim = LoadObject<UBlendSpace>(nullptr, *ObjectPath(RifleFolder, TEXT("AO_Rifle")));

			if (Idle == nullptr || Aim == nullptr)
			{
				Fail(TEXT("the copied idle or aim offset is missing."));

				return;
			}

			// Which of the aim offset's two axes is the pitch, read from where its up and centre poses sit: the axes are
			// unnamed, -1 to 1. SpaceMMO::Rifle::AimOffsetInput was measured with the poses where they are, so that is checked.
			FVector Centre(NAN), Up(NAN), Down(NAN);

			for (const FBlendSample& Sample : Aim->GetBlendSamples())
			{
				const FString Name = GetNameSafe(Sample.Animation);

				UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: AO_Rifle samples %s at (%.4f, %.4f)."), *Name, Sample.SampleValue.X,
					Sample.SampleValue.Y);

				if (Name.EndsWith(TEXT("_CC")))
				{
					Centre = Sample.SampleValue;
				}
				else if (Name.EndsWith(TEXT("_CU")))
				{
					Up = Sample.SampleValue;
				}
				else if (Name.EndsWith(TEXT("_CD")))
				{
					Down = Sample.SampleValue;
				}
			}

			using SpaceMMO::Rifle::AimDownInput;
			using SpaceMMO::Rifle::AimUpInput;

			const bool bPitchIsY = !Up.ContainsNaN() && !Centre.ContainsNaN() && !Down.ContainsNaN()
				&& FMath::IsNearlyEqual(Up.X, Centre.X) && FMath::IsNearlyEqual(Up.Y, AimUpInput, 0.001)
				&& FMath::IsNearlyZero(Centre.Y) && FMath::IsNearlyEqual(Down.Y, AimDownInput, 0.001);
			const bool bPitchIsX = !Up.ContainsNaN() && !Centre.ContainsNaN() && !Down.ContainsNaN()
				&& FMath::IsNearlyEqual(Up.Y, Centre.Y) && FMath::IsNearlyEqual(Up.X, AimUpInput, 0.001)
				&& FMath::IsNearlyZero(Centre.X) && FMath::IsNearlyEqual(Down.X, AimDownInput, 0.001);

			if (bPitchIsX == bPitchIsY)
			{
				Fail(FString::Printf(TEXT("AO_Rifle's up, centre and down poses are not at %.4f, 0 and %.4f along one axis, "
					"where SpaceMMO::Rifle's aim was measured."), AimUpInput, AimDownInput));

				return;
			}

			Human->Modify();
			Graph->Modify();

			UEdGraphPin* const Locomotion = DodgeIn->LinkedTo[0];
			const int32 X = Dodge->NodePosX;
			const int32 Y = Dodge->NodePosY;

			DodgeIn->BreakAllPinLinks();

			FGraphNodeCreator<UAnimGraphNode_SequencePlayer> MakeIdle(*Graph);
			UAnimGraphNode_SequencePlayer* const IdleNode = MakeIdle.CreateNode();
			IdleNode->NodePosX = X - 1500;
			IdleNode->NodePosY = Y + 300;
			MakeIdle.Finalize();
			IdleNode->SetAnimationAsset(Idle);

			FGraphNodeCreator<UAnimGraphNode_RotationOffsetBlendSpace> MakeAim(*Graph);
			UAnimGraphNode_RotationOffsetBlendSpace* const AimNode = MakeAim.CreateNode();
			AimNode->NodePosX = X - 1200;
			AimNode->NodePosY = Y + 300;
			MakeAim.Finalize();
			AimNode->SetAnimationAsset(Aim);

			FGraphNodeCreator<UAnimGraphNode_Slot> MakeSlot(*Graph);
			UAnimGraphNode_Slot* const SlotNode = MakeSlot.CreateNode();
			SlotNode->Node.SlotName = USpaceMMOBodyAnimInstance::RifleSlot;
			SlotNode->NodePosX = X - 900;
			SlotNode->NodePosY = Y + 300;
			MakeSlot.Finalize();

			FGraphNodeCreator<UAnimGraphNode_LayeredBoneBlend> MakeBlend(*Graph);
			UAnimGraphNode_LayeredBoneBlend* const Blend = MakeBlend.CreateNode();
			Blend->Node.bMeshSpaceRotationBlend = true;

			if (Blend->Node.LayerSetup.Num() < 1)
			{
				Blend->Node.LayerSetup.AddDefaulted();
			}

			Blend->Node.LayerSetup[0].BranchFilters.Reset();
			FBranchFilter UpperBody;
			UpperBody.BoneName = TEXT("spine_01");
			UpperBody.BlendDepth = 0;
			Blend->Node.LayerSetup[0].BranchFilters.Add(UpperBody);
			Blend->NodePosX = X - 650;
			Blend->NodePosY = Y;
			MakeBlend.Finalize();

			FGraphNodeCreator<UAnimGraphNode_LocalToComponentSpace> MakeToComponent(*Graph);
			UAnimGraphNode_LocalToComponentSpace* const ToComponent = MakeToComponent.CreateNode();
			ToComponent->NodePosX = X - 450;
			ToComponent->NodePosY = Y;
			MakeToComponent.Finalize();

			FGraphNodeCreator<UAnimGraphNode_TwoBoneIK> MakeIK(*Graph);
			UAnimGraphNode_TwoBoneIK* const IK = MakeIK.CreateNode();
			ConfigureLeftHand(*IK);

			IK->NodePosX = X - 300;
			IK->NodePosY = Y;
			MakeIK.Finalize();

			// A shown pin's default overrides the node's own value, so the joint target is not a pin at all: the list of
			// optional pins exists only once the node has made its pins. The effector is one, read from LeftHandAt
			// (FitLeftHand, task 225).
			for (int32 Index = 0; Index < IK->ShowPinForProperties.Num(); ++Index)
			{
				const FName Property = IK->ShowPinForProperties[Index].PropertyName;

				if (Property == TEXT("JointTargetLocation"))
				{
					IK->SetPinVisibility(false, Index);
				}
			}

			FGraphNodeCreator<UAnimGraphNode_ComponentToLocalSpace> MakeToLocal(*Graph);
			UAnimGraphNode_ComponentToLocalSpace* const ToLocal = MakeToLocal.CreateNode();
			ToLocal->NodePosX = X - 150;
			ToLocal->NodePosY = Y;
			MakeToLocal.Finalize();

			UK2Node_VariableGet* const AlphaForBlend = Get(Graph, TEXT("RifleAlpha"), X - 850, Y + 150);
			UK2Node_VariableGet* const AlphaForIK = Get(Graph, TEXT("RifleAlpha"), X - 500, Y + 200);
			UK2Node_VariableGet* const Pitch = Get(Graph, TEXT("AimPitchInput"), X - 1400, Y + 450);

			Link(Graph, Locomotion, In(Blend, TEXT("BasePose")), TEXT("locomotion to the blend's base"));
			Link(Graph, Out(IdleNode), In(AimNode, TEXT("BasePose")), TEXT("idle to the aim offset"));
			Link(Graph, Out(Pitch), In(AimNode, bPitchIsY ? TEXT("Y") : TEXT("X")), TEXT("AimPitchInput to the aim offset"));
			Link(Graph, Out(AimNode), In(SlotNode, TEXT("Source")), TEXT("aim offset to the Rifle slot"));
			Link(Graph, Out(SlotNode), In(Blend, TEXT("BlendPoses_0")), TEXT("Rifle slot to the blend"));
			Link(Graph, Out(AlphaForBlend), In(Blend, TEXT("BlendWeights_0")), TEXT("RifleAlpha to the blend"));
			Link(Graph, Out(Blend), In(ToComponent, TEXT("LocalPose")), TEXT("blend to component space"));
			Link(Graph, Out(ToComponent), In(IK, TEXT("ComponentPose")), TEXT("component space to the IK"));
			Link(Graph, Out(AlphaForIK), In(IK, TEXT("Alpha")), TEXT("RifleAlpha to the IK"));
			Link(Graph, Out(IK), In(ToLocal, TEXT("ComponentPose")), TEXT("IK to local space"));
			Link(Graph, Out(ToLocal), DodgeIn, TEXT("local space to the dodge slot"));

			FitLeftHand(Human, Graph);
			FitStrafe(Human, Graph);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Human);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: ABP_Human's rifle chain is in; the aim offset's pitch is its %s."),
				bPitchIsY ? TEXT("Y") : TEXT("X"));
		}

		/** Walks back from the output, as the game will evaluate it, and says what it finds. */
		void Measure(UAnimBlueprint* Human)
		{
			UEdGraph* const Graph = AnimGraphOf(Human);
			TArray<FString> Chain;
			UEdGraphNode* Node = nullptr;

			for (UEdGraphNode* const Each : Graph->Nodes)
			{
				Node = Cast<UAnimGraphNode_Root>(Each) != nullptr ? Each : Node;
			}

			// The pose input of each node: Result, Source, ComponentPose, LocalPose; at the blend, BasePose and BlendPoses_0;
			// at the strafe's blend, A, the locomotion.
			const TCHAR* const PoseInputs[] = {TEXT("Result"), TEXT("Source"), TEXT("ComponentPose"), TEXT("LocalPose"), TEXT("BasePose"),
				TEXT("A")};

			for (int32 Step = 0; Node != nullptr && Step < 12; ++Step)
			{
				Chain.Add(Node->GetClass()->GetName().Replace(TEXT("AnimGraphNode_"), TEXT("")));

				UEdGraphPin* Next = nullptr;

				for (const TCHAR* const Name : PoseInputs)
				{
					UEdGraphPin* const Pin = Node->FindPin(Name, EGPD_Input);
					Next = Next == nullptr && Pin != nullptr && Pin->LinkedTo.Num() == 1 ? Pin : Next;
				}

				Node = Next != nullptr ? Next->LinkedTo[0]->GetOwningNode() : nullptr;
			}

			const FString Read = FString::Join(Chain, TEXT(" <- "));

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: from the output back: %s"), *Read);

			if (!Read.StartsWith(TEXT("Root <- Slot <- ComponentToLocalSpace <- ModifyBone <- TwoBoneIK <- LocalToComponentSpace <- LayeredBoneBlend <- ")))
			{
				Fail(TEXT("the rifle chain is not between the output and the locomotion."));
			}

			if (!Read.Contains(TEXT("LayeredBoneBlend <- TwoWayBlend <- StateMachine")))
			{
				Fail(TEXT("the strafe's blend is not between the rifle's upper body and the locomotion."));
			}
		}

		int32 Run(const bool bClipsOnly)
		{
			USkeleton* const Body = LoadObject<USkeleton>(nullptr, BodySkeletonPath);
			USkeleton* const Template = LoadObject<USkeleton>(nullptr, TemplateSkeletonPath);
			UAnimBlueprint* const Human = LoadObject<UAnimBlueprint>(nullptr, HumanPath);

			if (Body == nullptr || Template == nullptr || Human == nullptr)
			{
				Fail(TEXT("could not load the skeletons or ABP_Human."));

				return 1;
			}

			if (Human->TargetSkeleton != Body)
			{
				Fail(FString::Printf(TEXT("ABP_Human plays on %s, not the skeleton this was written for."), *GetNameSafe(Human->TargetSkeleton)));

				return 1;
			}

			CopyClips(Body, Template);

			// A clip added to the list, and nothing about how the rifle is held.
			if (bClipsOnly)
			{
				return Problems > 0 ? 1 : 0;
			}

			MarkSteps();
			Walk = BuildGait(Body, SpaceMMO::Rifle::StrafeWalkSpace, TEXT("Walk"));
			Jog = BuildGait(Body, SpaceMMO::Rifle::StrafeJogSpace, TEXT("Jog"));
			RegisterSlot(Body);
			Reparent(Human);

			if (Problems > 0)
			{
				return 1;
			}

			BuildChain(Human);

			if (Compile(Human))
			{
				Save(Human);
			}

			for (const TCHAR* const Path : ChildPaths)
			{
				if (UAnimBlueprint* const Child = LoadObject<UAnimBlueprint>(nullptr, Path))
				{
					if (Compile(Child))
					{
						Save(Child);
					}
				}
				else
				{
					Fail(FString::Printf(TEXT("no %s."), Path));
				}
			}

			Measure(Human);

			UE_LOG(LogSpaceMMOAuthoring, Display, TEXT("Rifle: Result: %s"),
				Problems == 0 ? TEXT("Succeeded") : *FString::Printf(TEXT("FAILED, %d problem(s)"), Problems));

			return Problems == 0 ? 0 : 1;
		}
	};
}

USpaceMMOBuildRifleCommandlet::USpaceMMOBuildRifleCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USpaceMMOBuildRifleCommandlet::Main(const FString& Params)
{
	FRun Run;

	return Run.Run(FParse::Param(*Params, TEXT("clips")));
}
