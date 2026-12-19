#include "SpaceMMOBuildShotEffectsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Factories/MaterialFactoryNew.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "Stateless/NiagaraStatelessDistribution.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"

DEFINE_LOG_CATEGORY_STATIC(LogSpaceMMOShotEffects, Log, All);

namespace
{
	const TCHAR* const Folder = TEXT("/Game/Weapons/LaserRifle/FX");

	/** Epic's lightweight directional burst: one stateless emitter, a cone of velocity-aligned sprites. */
	const TCHAR* const BurstTemplate =
		TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurstLightweight.DirectionalBurstLightweight");

	FString ObjectPath(const TCHAR* Name)
	{
		return FString::Printf(TEXT("%s/%s.%s"), Folder, Name, Name);
	}

	void Dump(UObject* Root)
	{
		TArray<UObject*> Objects{Root};
		GetObjectsWithOuter(Root, Objects, true);

		for (UObject* const Object : Objects)
		{
			UE_LOG(LogSpaceMMOShotEffects, Display, TEXT("== %s (%s)"), *Object->GetPathName(), *Object->GetClass()->GetName());

			for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_Edit))
				{
					continue;
				}

				FString Text;
				It->ExportText_InContainer(0, Text, Object, Object, Object, PPF_None);

				UE_LOG(LogSpaceMMOShotEffects, Display, TEXT("   %s = %s"), *It->GetName(), *Text.Left(600));
			}
		}
	}

	/** A curve key: a normalised age and a value per channel. */
	struct FKey
	{
		FKey(const float InAge, std::initializer_list<float> InValues) : Age(InAge), Values(InValues) {}

		float Age;
		TArray<float> Values;
	};

	struct FRun
	{
		int32 Problems = 0;

		const FDateTime StartedAt = FDateTime::UtcNow();

		void Fail(const FString& Why)
		{
			UE_LOG(LogSpaceMMOShotEffects, Error, TEXT("Shot effects: %s"), *Why);

			++Problems;
		}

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

			UE_LOG(LogSpaceMMOShotEffects, Display, TEXT("Shot effects: saved %s."), *Filename);

			return true;
		}

		// ---- Reflection: the stateless emitter's modules are Niagara-internal classes, set by property name. ----

		UObject* Inside(UObject* Root, const TCHAR* ClassName)
		{
			TArray<UObject*> Objects;
			GetObjectsWithOuter(Root, Objects, true);

			for (UObject* const Object : Objects)
			{
				if (Object->GetClass()->GetName() == ClassName)
				{
					return Object;
				}
			}

			Fail(FString::Printf(TEXT("%s has no %s."), *Root->GetName(), ClassName));

			return nullptr;
		}

		FProperty* Find(UObject* Object, const TCHAR* Name)
		{
			FProperty* const Property = Object != nullptr ? Object->GetClass()->FindPropertyByName(Name) : nullptr;

			if (Property == nullptr && Object != nullptr)
			{
				Fail(FString::Printf(TEXT("%s has no property %s."), *Object->GetClass()->GetName(), Name));
			}

			return Property;
		}

		void Text(UObject* Object, const TCHAR* Name, const TCHAR* Value)
		{
			if (FProperty* const Property = Find(Object, Name))
			{
				if (Property->ImportText_InContainer(Value, Object, Object, PPF_None) == nullptr)
				{
					Fail(FString::Printf(TEXT("%s.%s would not take %s."), *Object->GetClass()->GetName(), Name, Value));
				}
			}
		}

		void Enable(UObject* Module, const bool bEnabled)
		{
			Text(Module, TEXT("bModuleEnabled"), bEnabled ? TEXT("True") : TEXT("False"));
		}

		FNiagaraDistributionBase* Distribution(UObject* Object, const TCHAR* Name)
		{
			const FStructProperty* const Property = CastField<FStructProperty>(Find(Object, Name));

			if (Property == nullptr || !Property->Struct->IsChildOf(FNiagaraDistributionBase::StaticStruct()))
			{
				Fail(FString::Printf(TEXT("%s is not a distribution."), Name));

				return nullptr;
			}

			return Property->ContainerPtrToValuePtr<FNiagaraDistributionBase>(Object);
		}

		/** One value for every channel, or one per channel. */
		void Constant(UObject* Object, const TCHAR* Name, std::initializer_list<float> Values)
		{
			if (FNiagaraDistributionBase* const D = Distribution(Object, Name))
			{
				D->Mode = Values.size() == 1 ? ENiagaraDistributionMode::UniformConstant : ENiagaraDistributionMode::NonUniformConstant;
				D->ChannelConstantsAndRanges = TArray<float>(Values);
				D->UpdateValuesFromDistribution();
			}
		}

		/** A random value between Low and High: one pair for every channel, or the lows then the highs per channel. */
		void Range(UObject* Object, const TCHAR* Name, std::initializer_list<float> Lows, std::initializer_list<float> Highs)
		{
			if (FNiagaraDistributionBase* const D = Distribution(Object, Name))
			{
				D->Mode = Lows.size() == 1 ? ENiagaraDistributionMode::UniformRange : ENiagaraDistributionMode::NonUniformRange;
				D->ChannelConstantsAndRanges = TArray<float>(Lows);
				D->ChannelConstantsAndRanges.Append(TArray<float>(Highs));
				D->UpdateValuesFromDistribution();
			}
		}

		/** Over a particle's life: keys of (normalised age, a value per channel). */
		void Curve(UObject* Object, const TCHAR* Name, std::initializer_list<FKey> KeyList)
		{
			FNiagaraDistributionBase* const D = Distribution(Object, Name);
			const TArray<FKey> Keys(KeyList);

			if (D == nullptr || Keys.IsEmpty())
			{
				return;
			}

			const int32 Channels = Keys[0].Values.Num();

			D->Mode = Channels == 1 ? ENiagaraDistributionMode::UniformCurve : ENiagaraDistributionMode::NonUniformCurve;
			D->ChannelCurves.SetNum(Channels);

			for (int32 Channel = 0; Channel < Channels; ++Channel)
			{
				D->ChannelCurves[Channel].Reset();

				for (const FKey& Key : Keys)
				{
					D->ChannelCurves[Channel].AddKey(Key.Age, Key.Values[Channel]);
				}
			}

			D->UpdateValuesFromDistribution();
		}

		/** Reads a gravity the game sets per burst, as the planet's down is nobody's fixed axis. */
		void BindGravity(UNiagaraSystem* System, UObject* Acceleration)
		{
			const FNiagaraVariable Gravity(FNiagaraTypeDefinition::GetVec3Def(), TEXT("User.Gravity"));

			FNiagaraUserRedirectionParameterStore& User = System->GetExposedParameters();

			if (User.IndexOf(Gravity) == INDEX_NONE)
			{
				User.AddParameter(Gravity, true, true);
			}

			User.SetParameterValue(FVector3f(0.0f, 0.0f, -980.0f), Gravity);

			if (FNiagaraDistributionBase* const D = Distribution(Acceleration, TEXT("AccelerationDistribution")))
			{
				D->Mode = ENiagaraDistributionMode::Binding;
				D->ParameterBinding = FNiagaraVariableBase(FNiagaraTypeDefinition::GetVec3Def(), TEXT("User.Gravity"));
			}

			Text(Acceleration, TEXT("CoordinateSpace"), TEXT("World"));
			Enable(Acceleration, true);
		}

		/** The particles begin in a colour the game sets per burst, User.Tint. */
		void BindTint(UNiagaraSystem* System, UObject* Init)
		{
			const FNiagaraVariable Tint(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Tint"));

			FNiagaraUserRedirectionParameterStore& User = System->GetExposedParameters();

			if (User.IndexOf(Tint) == INDEX_NONE)
			{
				User.AddParameter(Tint, true, true);
			}

			User.SetParameterValue(FLinearColor::White, Tint);

			if (FNiagaraDistributionBase* const D = Distribution(Init, TEXT("ColorDistribution")))
			{
				D->Mode = ENiagaraDistributionMode::Binding;
				D->ParameterBinding = FNiagaraVariableBase(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Tint"));
			}
		}

		void SpawnCount(UObject* Emitter, const int32 Low, const int32 High)
		{
			const FArrayProperty* const Infos = CastField<FArrayProperty>(Find(Emitter, TEXT("SpawnInfos")));

			if (Infos == nullptr)
			{
				return;
			}

			FScriptArrayHelper Array(Infos, Infos->ContainerPtrToValuePtr<void>(Emitter));
			const FStructProperty* const Info = CastField<FStructProperty>(Infos->Inner);
			const FProperty* const Amount = Info != nullptr ? Info->Struct->FindPropertyByName(TEXT("Amount")) : nullptr;

			if (Array.Num() != 1 || Amount == nullptr)
			{
				Fail(TEXT("the burst's spawn is not the one entry it was."));

				return;
			}

			const FString Value = FString::Printf(TEXT("(Mode=UniformRange,Min=%d,Max=%d)"), Low, High);

			Amount->ImportText_InContainer(*Value, Array.GetRawPtr(0), Emitter, PPF_None);
		}

		/** The template, copied once; run again, the copy is set up again in place. */
		UNiagaraSystem* Copy(const TCHAR* Name)
		{
			if (UNiagaraSystem* const Existing = LoadObject<UNiagaraSystem>(nullptr, *ObjectPath(Name)))
			{
				return Existing;
			}

			UNiagaraSystem* const Template = LoadObject<UNiagaraSystem>(nullptr, BurstTemplate);

			if (Template == nullptr)
			{
				Fail(TEXT("Niagara's lightweight burst template is missing."));

				return nullptr;
			}

			IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();

			return Cast<UNiagaraSystem>(Tools.DuplicateAsset(Name, Folder, Template));
		}

		struct FBurst
		{
			UNiagaraSystem* System = nullptr;
			UObject* Emitter = nullptr;
			UObject* Renderer = nullptr;

			UObject* Module(FRun& Run, const TCHAR* Kind) const
			{
				return Run.Inside(Emitter, *FString::Printf(TEXT("NiagaraStatelessModule_%s"), Kind));
			}
		};

		bool Open(const TCHAR* Name, FBurst& Out)
		{
			Out.System = Copy(Name);
			Out.Emitter = Out.System != nullptr ? Inside(Out.System, TEXT("NiagaraStatelessEmitter")) : nullptr;
			Out.Renderer = Out.Emitter != nullptr ? Inside(Out.Emitter, TEXT("NiagaraSpriteRendererProperties")) : nullptr;

			return Out.Renderer != nullptr;
		}

		void Finish(const FBurst& Burst)
		{
			TArray<UObject*> Objects;
			GetObjectsWithOuter(Burst.Emitter, Objects, true);

			for (UObject* const Object : Objects)
			{
				Object->PostEditChange();
			}

			Burst.Emitter->PostEditChange();
			Burst.System->PostEditChange();
			Burst.System->RequestCompile(false);
			Burst.System->WaitForCompilationComplete(true);

			Dump(Burst.Emitter);
			Save(Burst.System);
		}

		/**
		 * Sparks where a bolt lands on anything (14 December, toned down from the concept's thirty): white-hot, cooling
		 * through orange, thrown off the surface in a cone round its normal -- the component's Z -- and falling along
		 * User.Gravity, which the game sets to the planet's down there.
		 */
		void Sparks()
		{
			FBurst Burst;

			if (!Open(TEXT("NS_BoltSparks"), Burst))
			{
				return;
			}

			SpawnCount(Burst.Emitter, 12, 18);
			Text(Burst.Emitter, TEXT("FixedBounds"), TEXT("(Min=(X=-300,Y=-300,Z=-300),Max=(X=300,Y=300,Z=300),IsValid=True)"));

			UObject* const Init = Burst.Module(*this, TEXT("InitializeParticle"));
			Range(Init, TEXT("LifetimeDistribution"), {0.3f}, {0.6f});
			Constant(Init, TEXT("ColorDistribution"), {9.0f, 3.2f, 0.9f, 1.0f});
			Range(Init, TEXT("SpriteSizeDistribution"), {0.8f, 4.0f}, {1.4f, 9.0f});

			UObject* const Velocity = Burst.Module(*this, TEXT("AddVelocity"));
			Range(Velocity, TEXT("ConeVelocityDistribution"), {200.0f}, {550.0f});
			Text(Velocity, TEXT("ConeAngle"), TEXT("60.0"));

			Range(Burst.Module(*this, TEXT("Drag")), TEXT("DragDistribution"), {1.5f}, {2.5f});

			Enable(Burst.Module(*this, TEXT("GravityForce")), false);
			BindGravity(Burst.System, Burst.Module(*this, TEXT("AccelerationForce")));

			// White-hot at the start (the initial orange with its green and blue lifted), orange by a quarter, dark at the end.
			Curve(Burst.Module(*this, TEXT("ScaleColor")), TEXT("ScaleDistribution"), {
				{0.0f, {1.0f, 2.2f, 5.0f, 1.0f}},
				{0.25f, {1.0f, 1.0f, 1.0f, 1.0f}},
				{1.0f, {0.35f, 0.12f, 0.04f, 0.0f}},
			});

			Text(Burst.Renderer, TEXT("bCastShadows"), TEXT("False"));

			Finish(Burst);
		}

		/** A small puff of pale dust where a bolt lands on the ground: soft, slow, swelling and gone in about a second. */
		void Dust(UMaterialInterface* Material)
		{
			FBurst Burst;

			if (Material == nullptr || !Open(TEXT("NS_BoltDust"), Burst))
			{
				return;
			}

			SpawnCount(Burst.Emitter, 4, 6);
			Text(Burst.Emitter, TEXT("FixedBounds"), TEXT("(Min=(X=-200,Y=-200,Z=-200),Max=(X=200,Y=200,Z=200),IsValid=True)"));

			UObject* const Init = Burst.Module(*this, TEXT("InitializeParticle"));
			Range(Init, TEXT("LifetimeDistribution"), {0.8f}, {1.1f});
			Constant(Init, TEXT("ColorDistribution"), {0.62f, 0.57f, 0.47f, 0.45f});
			Range(Init, TEXT("SpriteSizeDistribution"), {18.0f}, {30.0f});

			UObject* const Velocity = Burst.Module(*this, TEXT("AddVelocity"));
			Range(Velocity, TEXT("ConeVelocityDistribution"), {40.0f}, {110.0f});
			Text(Velocity, TEXT("ConeAngle"), TEXT("75.0"));

			Range(Burst.Module(*this, TEXT("Drag")), TEXT("DragDistribution"), {2.5f}, {3.5f});
			Enable(Burst.Module(*this, TEXT("GravityForce")), false);
			Enable(Burst.Module(*this, TEXT("AccelerationForce")), false);

			// The template stretches its sprites with speed, which suits a spark and not a puff.
			Enable(Burst.Module(*this, TEXT("ScaleSpriteSizeBySpeed")), false);

			UObject* const Grow = Burst.Module(*this, TEXT("ScaleSpriteSize"));
			Curve(Grow, TEXT("ScaleDistribution"), {{0.0f, {1.0f}}, {1.0f, {2.4f}}});
			Enable(Grow, true);

			Curve(Burst.Module(*this, TEXT("ScaleColor")), TEXT("ScaleDistribution"), {
				{0.0f, {1.0f, 1.0f, 1.0f, 0.0f}},
				{0.1f, {1.0f, 1.0f, 1.0f, 1.0f}},
				{1.0f, {1.0f, 1.0f, 1.0f, 0.0f}},
			});

			Text(Burst.Renderer, TEXT("Alignment"), TEXT("Unaligned"));
			Text(Burst.Renderer, TEXT("bCastShadows"), TEXT("False"));
			Text(Burst.Renderer, TEXT("Material"), *FString::Printf(TEXT("/Script/Engine.Material'%s'"), *Material->GetPathName()));

			Finish(Burst);
		}

		// ---- Vent (task 231). Each particle begins in User.Tint, whose alpha or brightness is the heat let go. ----

		/** What a puff and not a spark needs of the template: no gravity, no stretch, facing the camera, growing. */
		void Puff(const FBurst& Burst, UMaterialInterface* Material, const float Growth)
		{
			Enable(Burst.Module(*this, TEXT("GravityForce")), false);
			Enable(Burst.Module(*this, TEXT("AccelerationForce")), false);
			Enable(Burst.Module(*this, TEXT("ScaleSpriteSizeBySpeed")), false);

			UObject* const Grow = Burst.Module(*this, TEXT("ScaleSpriteSize"));
			Curve(Grow, TEXT("ScaleDistribution"), {{0.0f, {1.0f}}, {0.3f, {1.0f + (Growth - 1.0f) * 0.6f}}, {1.0f, {Growth}}});
			Enable(Grow, true);

			Text(Burst.Renderer, TEXT("Alignment"), TEXT("Unaligned"));
			Text(Burst.Renderer, TEXT("bCastShadows"), TEXT("False"));
			Text(Burst.Renderer, TEXT("Material"), *FString::Printf(TEXT("/Script/Engine.Material'%s'"), *Material->GetPathName()));
		}

		/**
		 * The dust the blast drives out along the ground: every puff thrown within ten degrees of level at about the same
		 * speed, and stopped by the air at about the blast's reach (speed over drag: 3.8 to 4.9 m), most of the way there in
		 * the third of a second the hot edge takes. Lit orange by its own heat at first, pale sand after.
		 */
		void VentDust(UMaterialInterface* Material)
		{
			FBurst Burst;

			if (Material == nullptr || !Open(TEXT("NS_VentDust"), Burst))
			{
				return;
			}

			SpawnCount(Burst.Emitter, 110, 120);
			Text(Burst.Emitter, TEXT("FixedBounds"), TEXT("(Min=(X=-650,Y=-650,Z=-300),Max=(X=650,Y=650,Z=300),IsValid=True)"));

			UObject* const Init = Burst.Module(*this, TEXT("InitializeParticle"));
			Range(Init, TEXT("LifetimeDistribution"), {0.75f}, {1.55f});
			BindTint(Burst.System, Init);
			Range(Init, TEXT("SpriteSizeDistribution"), {36.0f}, {60.0f});

			UObject* const Velocity = Burst.Module(*this, TEXT("AddVelocity"));
			Range(Velocity, TEXT("ConeVelocityDistribution"), {2100.0f}, {2700.0f});
			Text(Velocity, TEXT("ConeAngle"), TEXT("180.0"));
			Text(Velocity, TEXT("InnerCone"), TEXT("160.0"));

			Constant(Burst.Module(*this, TEXT("Drag")), TEXT("DragDistribution"), {5.5f});

			Puff(Burst, Material, 2.2f);

			Curve(Burst.Module(*this, TEXT("ScaleColor")), TEXT("ScaleDistribution"), {
				{0.0f, {2.6f, 1.7f, 1.1f, 0.0f}},
				{0.05f, {2.2f, 1.5f, 1.0f, 0.5f}},
				{0.22f, {0.80f, 0.70f, 0.54f, 0.5f}},
				{1.0f, {0.80f, 0.70f, 0.54f, 0.0f}},
			});

			Finish(Burst);
		}

		/** The shroud's jets: white-hot streaks off the top of the rifle in a fan, up to a metre long, gone in half a second. */
		void VentJets()
		{
			FBurst Burst;

			if (!Open(TEXT("NS_VentJets"), Burst))
			{
				return;
			}

			SpawnCount(Burst.Emitter, 34, 40);
			Text(Burst.Emitter, TEXT("FixedBounds"), TEXT("(Min=(X=-200,Y=-200,Z=-200),Max=(X=200,Y=200,Z=200),IsValid=True)"));

			UObject* const Init = Burst.Module(*this, TEXT("InitializeParticle"));
			Range(Init, TEXT("LifetimeDistribution"), {0.15f}, {0.5f});
			BindTint(Burst.System, Init);
			Range(Init, TEXT("SpriteSizeDistribution"), {2.0f, 10.0f}, {4.0f, 22.0f});

			UObject* const Velocity = Burst.Module(*this, TEXT("AddVelocity"));
			Range(Velocity, TEXT("ConeVelocityDistribution"), {400.0f}, {1000.0f});
			Text(Velocity, TEXT("ConeAngle"), TEXT("130.0"));

			Constant(Burst.Module(*this, TEXT("Drag")), TEXT("DragDistribution"), {9.0f});

			Enable(Burst.Module(*this, TEXT("GravityForce")), false);
			Enable(Burst.Module(*this, TEXT("AccelerationForce")), false);

			Curve(Burst.Module(*this, TEXT("ScaleColor")), TEXT("ScaleDistribution"), {
				{0.0f, {9.0f, 7.0f, 4.5f, 1.0f}},
				{0.3f, {9.0f, 3.2f, 0.9f, 0.8f}},
				{1.0f, {3.0f, 0.6f, 0.1f, 0.0f}},
			});

			Text(Burst.Renderer, TEXT("bCastShadows"), TEXT("False"));

			Finish(Burst);
		}

		/** And the steam after them: pale wisps rising off the shroud for about a second. */
		void VentSteam(UMaterialInterface* Material)
		{
			FBurst Burst;

			if (Material == nullptr || !Open(TEXT("NS_VentSteam"), Burst))
			{
				return;
			}

			SpawnCount(Burst.Emitter, 14, 18);
			Text(Burst.Emitter, TEXT("FixedBounds"), TEXT("(Min=(X=-200,Y=-200,Z=-200),Max=(X=200,Y=200,Z=200),IsValid=True)"));

			UObject* const Init = Burst.Module(*this, TEXT("InitializeParticle"));
			Range(Init, TEXT("LifetimeDistribution"), {0.6f}, {1.4f});
			BindTint(Burst.System, Init);
			Range(Init, TEXT("SpriteSizeDistribution"), {9.0f}, {15.0f});

			UObject* const Velocity = Burst.Module(*this, TEXT("AddVelocity"));
			Range(Velocity, TEXT("ConeVelocityDistribution"), {35.0f}, {110.0f});
			Text(Velocity, TEXT("ConeAngle"), TEXT("50.0"));

			Constant(Burst.Module(*this, TEXT("Drag")), TEXT("DragDistribution"), {1.0f});

			Puff(Burst, Material, 3.0f);

			Curve(Burst.Module(*this, TEXT("ScaleColor")), TEXT("ScaleDistribution"), {
				{0.0f, {1.0f, 0.98f, 0.94f, 0.0f}},
				{0.2f, {1.0f, 0.98f, 0.94f, 0.3f}},
				{1.0f, {1.0f, 0.98f, 0.94f, 0.0f}},
			});

			Finish(Burst);
		}

		// ---- Materials ----

		UMaterial* NewMaterial(const TCHAR* Name)
		{
			const FString PackageName = FString(Folder) / Name;

			// Rebuilt from nothing each run, so the graph below is the whole of it. The old one is moved out of the way
			// rather than emptied: a commandlet's loaded asset is rooted, and deleting its nodes asserts.
			if (UMaterial* const Existing = LoadObject<UMaterial>(nullptr, *ObjectPath(Name)))
			{
				Existing->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			}

			UPackage* const Package = CreatePackage(*PackageName);
			Package->FullyLoad();

			UMaterialFactoryNew* const Factory = NewObject<UMaterialFactoryNew>();
			UMaterial* const Material = Cast<UMaterial>(Factory->FactoryCreateNew(
				UMaterial::StaticClass(), Package, FName(Name), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));

			if (Material != nullptr)
			{
				FAssetRegistryModule::AssetCreated(Material);
			}

			return Material;
		}

		template <typename T>
		T* Node(UMaterial* Material, const int32 X, const int32 Y)
		{
			return Cast<T>(UMaterialEditingLibrary::CreateMaterialExpression(Material, T::StaticClass(), X, Y));
		}

		void Wire(bool bWired, const TCHAR* What)
		{
			if (!bWired)
			{
				Fail(FString::Printf(TEXT("%s's graph did not wire up."), What));
			}
		}

		/** 0 at the middle of the UVs, 1 at the edge of the inscribed circle. */
		UMaterialExpression* FromCentre(UMaterial* Material)
		{
			auto* const UV = Node<UMaterialExpressionTextureCoordinate>(Material, -1400, 0);
			auto* const Middle = Node<UMaterialExpressionConstant2Vector>(Material, -1400, 120);
			Middle->R = 0.5f;
			Middle->G = 0.5f;

			auto* const Distance = Node<UMaterialExpressionDistance>(Material, -1200, 40);
			auto* const Double = Node<UMaterialExpressionMultiply>(Material, -1050, 40);
			Double->ConstB = 2.0f;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(UV, TEXT(""), Distance, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Middle, TEXT(""), Distance, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Distance, TEXT(""), Double, TEXT("A")),
				*Material->GetName());

			return Double;
		}

		/** Saturate((1 - D * Scale)) ^ Exponent. */
		UMaterialExpression* Falloff(UMaterial* Material, UMaterialExpression* D, const float Scale, const float Exponent, const int32 Y)
		{
			auto* const Scaled = Node<UMaterialExpressionMultiply>(Material, -900, Y);
			Scaled->ConstB = Scale;
			auto* const Inverse = Node<UMaterialExpressionOneMinus>(Material, -780, Y);
			auto* const Clamped = Node<UMaterialExpressionSaturate>(Material, -660, Y);
			auto* const Shaped = Node<UMaterialExpressionPower>(Material, -540, Y);
			Shaped->ConstExponent = Exponent;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(D, TEXT(""), Scaled, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Scaled, TEXT(""), Inverse, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Inverse, TEXT(""), Clamped, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Clamped, TEXT(""), Shaped, TEXT("Base")),
				TEXT("a falloff"));

			return Shaped;
		}

		/**
		 * The scorch a bolt leaves on the ground: a dark round mark with a soft edge, its middle glowing orange as it cools.
		 * Fade (1 to 0) is how much of it is left; Glow (1 to 0) how hot its middle still is. The game drives both.
		 */
		UMaterial* Scorch()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_BoltScorch"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the scorch material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_DeferredDecal;
			Material->BlendMode = BLEND_Translucent;

			UMaterialExpression* const D = FromCentre(Material);
			UMaterialExpression* const Edge = Falloff(Material, D, 1.0f, 0.6f, 0);
			UMaterialExpression* const Middle = Falloff(Material, D, 1.7f, 2.0f, 250);

			auto* const Fade = Node<UMaterialExpressionScalarParameter>(Material, -540, -150);
			Fade->ParameterName = TEXT("Fade");
			Fade->DefaultValue = 1.0f;

			auto* const Opacity = Node<UMaterialExpressionMultiply>(Material, -300, -60);

			auto* const Dark = Node<UMaterialExpressionConstant3Vector>(Material, -300, -300);
			Dark->Constant = FLinearColor(0.025f, 0.02f, 0.015f);

			auto* const Rough = Node<UMaterialExpressionConstant>(Material, -300, -200);
			Rough->R = 1.0f;

			auto* const Hot = Node<UMaterialExpressionVectorParameter>(Material, -540, 400);
			Hot->ParameterName = TEXT("HotColour");
			Hot->DefaultValue = FLinearColor(8.0f, 2.0f, 0.35f);

			auto* const Glow = Node<UMaterialExpressionScalarParameter>(Material, -540, 520);
			Glow->ParameterName = TEXT("Glow");
			Glow->DefaultValue = 0.0f;

			auto* const HotGlow = Node<UMaterialExpressionMultiply>(Material, -300, 450);
			auto* const Emissive = Node<UMaterialExpressionMultiply>(Material, -150, 300);

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(Edge, TEXT(""), Opacity, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Fade, TEXT(""), Opacity, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Hot, TEXT(""), HotGlow, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Glow, TEXT(""), HotGlow, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(HotGlow, TEXT(""), Emissive, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Middle, TEXT(""), Emissive, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Dark, TEXT(""), MP_BaseColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Rough, TEXT(""), MP_Roughness)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Emissive, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity),
				TEXT("M_BoltScorch"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		/** Soft translucent puffs in the particle's colour and alpha, fading where they meet the ground. */
		UMaterial* DustMaterial()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_BoltDust"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the dust material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_Surface;
			Material->BlendMode = BLEND_Translucent;
			Material->SetShadingModel(MSM_Unlit);
			Material->bUsedWithNiagaraSprites = true;

			UMaterialExpression* const D = FromCentre(Material);
			UMaterialExpression* const Soft = Falloff(Material, D, 1.0f, 1.5f, 0);

			auto* const Colour = Node<UMaterialExpressionParticleColor>(Material, -540, -250);
			auto* const Alpha = Node<UMaterialExpressionMultiply>(Material, -300, 0);
			auto* const Fade = Node<UMaterialExpressionDepthFade>(Material, -150, 0);
			Fade->FadeDistanceDefault = 30.0f;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(Colour, TEXT("A"), Alpha, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Soft, TEXT(""), Alpha, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Alpha, TEXT(""), Fade, TEXT("Opacity"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Colour, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Fade, TEXT(""), MP_Opacity),
				TEXT("M_BoltDust"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		/**
		 * Vent's dust and steam: soft puffs lit by the scene, so dark at night and in shadow as the ground they came off is,
		 * in the particle's colour up to white. Anything of it over one is light of its own: dust the blast has made hot.
		 */
		UMaterial* PuffMaterial()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_VentPuff"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the puff material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_Surface;
			Material->BlendMode = BLEND_Translucent;
			Material->SetShadingModel(MSM_DefaultLit);
			Material->TranslucencyLightingMode = TLM_VolumetricNonDirectional;
			Material->bUsedWithNiagaraSprites = true;

			UMaterialExpression* const D = FromCentre(Material);
			UMaterialExpression* const Soft = Falloff(Material, D, 1.0f, 1.5f, 0);

			auto* const Colour = Node<UMaterialExpressionParticleColor>(Material, -900, -350);
			auto* const Base = Node<UMaterialExpressionSaturate>(Material, -540, -400);
			auto* const Over = Node<UMaterialExpressionSubtract>(Material, -700, -250);
			Over->ConstB = 1.0f;
			auto* const Hot = Node<UMaterialExpressionSaturate>(Material, -540, -250);
			auto* const HotGlow = Node<UMaterialExpressionMultiply>(Material, -300, -250);
			HotGlow->ConstB = 9.0f;

			auto* const Alpha = Node<UMaterialExpressionMultiply>(Material, -300, 0);
			auto* const Fade = Node<UMaterialExpressionDepthFade>(Material, -150, 0);
			Fade->FadeDistanceDefault = 30.0f;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(Colour, TEXT(""), Base, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Colour, TEXT(""), Over, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Over, TEXT(""), Hot, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Hot, TEXT(""), HotGlow, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Colour, TEXT("A"), Alpha, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Soft, TEXT(""), Alpha, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Alpha, TEXT(""), Fade, TEXT("Opacity"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Base, TEXT(""), MP_BaseColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(HotGlow, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Fade, TEXT(""), MP_Opacity),
				TEXT("M_VentPuff"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		/**
		 * The blast's light on the ground, and nothing but light: a hot edge at Radius (a share of the box's half-width), as
		 * bright as Edge, and a glow round the middle as bright as Ground. The game moves all three.
		 */
		UMaterial* VentRing()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_VentRing"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the ring material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_DeferredDecal;
			Material->BlendMode = BLEND_Translucent;

			const auto Scalar = [this, Material](const TCHAR* Name, const float Default, const int32 Y)
			{
				auto* const Made = Node<UMaterialExpressionScalarParameter>(Material, -1000, Y);
				Made->ParameterName = Name;
				Made->DefaultValue = Default;

				return Made;
			};

			UMaterialExpression* const D = FromCentre(Material);

			// One where the distance is the radius, nothing a twelfth of the box either side of it.
			auto* const Radius = Scalar(TEXT("Radius"), 0.5f, 600);
			auto* const Off = Node<UMaterialExpressionSubtract>(Material, -900, 550);
			auto* const Either = Node<UMaterialExpressionAbs>(Material, -800, 550);
			UMaterialExpression* const Band = Falloff(Material, Either, 12.0f, 2.0f, 550);
			auto* const Edge = Scalar(TEXT("Edge"), 0.0f, 700);
			auto* const EdgeLit = Node<UMaterialExpressionMultiply>(Material, -400, 550);
			auto* const EdgeColour = Node<UMaterialExpressionConstant3Vector>(Material, -400, 700);
			EdgeColour->Constant = FLinearColor(14.0f, 5.0f, 1.2f);
			auto* const EdgeOut = Node<UMaterialExpressionMultiply>(Material, -250, 600);

			// And about three metres of orange round the middle.
			UMaterialExpression* const Pool = Falloff(Material, D, 1.7f, 1.5f, 250);
			auto* const Ground = Scalar(TEXT("Ground"), 0.0f, 400);
			auto* const PoolLit = Node<UMaterialExpressionMultiply>(Material, -400, 250);
			auto* const PoolColour = Node<UMaterialExpressionConstant3Vector>(Material, -400, 400);
			PoolColour->Constant = FLinearColor(5.0f, 1.6f, 0.3f);
			auto* const PoolOut = Node<UMaterialExpressionMultiply>(Material, -250, 300);

			auto* const Both = Node<UMaterialExpressionAdd>(Material, -100, 450);
			auto* const Opacity = Node<UMaterialExpressionConstant>(Material, -100, 600);
			Opacity->R = 1.0f;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(D, TEXT(""), Off, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Radius, TEXT(""), Off, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Off, TEXT(""), Either, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Band, TEXT(""), EdgeLit, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Edge, TEXT(""), EdgeLit, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(EdgeLit, TEXT(""), EdgeOut, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(EdgeColour, TEXT(""), EdgeOut, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Pool, TEXT(""), PoolLit, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Ground, TEXT(""), PoolLit, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(PoolLit, TEXT(""), PoolOut, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(PoolColour, TEXT(""), PoolOut, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(EdgeOut, TEXT(""), Both, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(PoolOut, TEXT(""), Both, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Both, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity),
				TEXT("M_VentRing"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		/**
		 * One strip of an arc (USpaceMMOShockArcs): a white core down the middle of the plane's V, in a soft ice glow to its
		 * edges, at the game's Strength. Over many instances of one plane, and seen from either side.
		 */
		UMaterial* ShockArc()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_ShockArc"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the arc material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_Surface;
			Material->BlendMode = BLEND_Translucent;
			Material->SetShadingModel(MSM_Unlit);
			Material->TwoSided = true;
			Material->bUsedWithInstancedStaticMeshes = true;

			// Nothing along the middle of V, one at either edge.
			auto* const UV = Node<UMaterialExpressionTextureCoordinate>(Material, -1500, 0);
			auto* const V = Node<UMaterialExpressionComponentMask>(Material, -1380, 0);
			V->R = false;
			V->G = true;
			V->B = false;
			V->A = false;
			auto* const Off = Node<UMaterialExpressionSubtract>(Material, -1260, 0);
			Off->ConstB = 0.5f;
			auto* const Either = Node<UMaterialExpressionAbs>(Material, -1140, 0);
			auto* const D = Node<UMaterialExpressionMultiply>(Material, -1020, 0);
			D->ConstB = 2.0f;

			UMaterialExpression* const Core = Falloff(Material, D, 3.2f, 0.7f, 250);
			UMaterialExpression* const Round = Falloff(Material, D, 1.0f, 2.0f, 0);

			auto* const Ice = Node<UMaterialExpressionConstant3Vector>(Material, -540, 450);
			Ice->Constant = FLinearColor(3.4f, 8.4f, 12.0f);
			auto* const White = Node<UMaterialExpressionConstant3Vector>(Material, -540, 550);
			White->Constant = FLinearColor(17.0f, 19.0f, 20.0f);
			auto* const Colour = Node<UMaterialExpressionLinearInterpolate>(Material, -300, 450);

			auto* const Strength = Node<UMaterialExpressionScalarParameter>(Material, -540, -150);
			Strength->ParameterName = TEXT("Strength");
			Strength->DefaultValue = 1.0f;
			auto* const Faint = Node<UMaterialExpressionMultiply>(Material, -400, 0);
			Faint->ConstB = 0.55f;
			auto* const Sum = Node<UMaterialExpressionAdd>(Material, -300, 100);
			auto* const Whole = Node<UMaterialExpressionSaturate>(Material, -200, 100);
			auto* const Opacity = Node<UMaterialExpressionMultiply>(Material, -100, 0);

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(UV, TEXT(""), V, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(V, TEXT(""), Off, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Off, TEXT(""), Either, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Either, TEXT(""), D, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Ice, TEXT(""), Colour, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(White, TEXT(""), Colour, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Core, TEXT(""), Colour, TEXT("Alpha"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Round, TEXT(""), Faint, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Faint, TEXT(""), Sum, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Core, TEXT(""), Sum, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Sum, TEXT(""), Whole, TEXT(""))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Whole, TEXT(""), Opacity, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Opacity, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Colour, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity),
				TEXT("M_ShockArc"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		/** The light at the feet of somebody slowed: a soft round of ice on the ground, at the game's Strength. */
		UMaterial* ShockPool()
		{
			UMaterial* const Material = NewMaterial(TEXT("M_ShockPool"));

			if (Material == nullptr)
			{
				Fail(TEXT("could not make the pool material."));

				return nullptr;
			}

			Material->MaterialDomain = MD_DeferredDecal;
			Material->BlendMode = BLEND_Translucent;

			UMaterialExpression* const Soft = Falloff(Material, FromCentre(Material), 1.0f, 1.8f, 0);

			auto* const Strength = Node<UMaterialExpressionScalarParameter>(Material, -540, 200);
			Strength->ParameterName = TEXT("Strength");
			Strength->DefaultValue = 1.0f;
			auto* const Lit = Node<UMaterialExpressionMultiply>(Material, -400, 100);
			auto* const Ice = Node<UMaterialExpressionConstant3Vector>(Material, -400, 250);
			Ice->Constant = FLinearColor(0.9f, 2.4f, 3.5f);
			auto* const Out = Node<UMaterialExpressionMultiply>(Material, -250, 150);
			auto* const Opacity = Node<UMaterialExpressionConstant>(Material, -250, 300);
			Opacity->R = 1.0f;

			Wire(UMaterialEditingLibrary::ConnectMaterialExpressions(Soft, TEXT(""), Lit, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Lit, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Lit, TEXT(""), Out, TEXT("A"))
				&& UMaterialEditingLibrary::ConnectMaterialExpressions(Ice, TEXT(""), Out, TEXT("B"))
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Out, TEXT(""), MP_EmissiveColor)
				&& UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity),
				TEXT("M_ShockPool"));

			UMaterialEditingLibrary::RecompileMaterial(Material);
			Save(Material);

			return Material;
		}

		int32 Run(const bool bVentOnly, const bool bShockOnly)
		{
			// The others are left as they are when only one ability's are asked for.
			if (!bVentOnly)
			{
				ShockArc();
				ShockPool();
			}

			if (bShockOnly)
			{
				return Done();
			}

			if (!bVentOnly)
			{
				UMaterial* const DustLook = DustMaterial();

				Scorch();
				Sparks();
				Dust(DustLook);
			}

			UMaterial* const PuffLook = PuffMaterial();

			VentRing();
			VentDust(PuffLook);
			VentJets();
			VentSteam(PuffLook);

			return Done();
		}

		int32 Done() const
		{
			UE_LOG(LogSpaceMMOShotEffects, Display, TEXT("Shot effects: %s, %d problem(s)."),
				Problems == 0 ? TEXT("Result: Succeeded") : TEXT("Result: FAILED"), Problems);

			return Problems == 0 ? 0 : 1;
		}
	};
}

USpaceMMOBuildShotEffectsCommandlet::USpaceMMOBuildShotEffectsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USpaceMMOBuildShotEffectsCommandlet::Main(const FString& Params)
{
	FString Assets;

	if (FParse::Param(*Params, TEXT("dump")) && FParse::Value(*Params, TEXT("assets="), Assets, false))
	{
		TArray<FString> Paths;
		Assets.ParseIntoArray(Paths, TEXT(";"));

		for (const FString& Path : Paths)
		{
			UObject* const Asset = LoadObject<UObject>(nullptr, *Path);

			if (Asset == nullptr)
			{
				UE_LOG(LogSpaceMMOShotEffects, Error, TEXT("Shot effects: no asset at %s."), *Path);

				return 1;
			}

			Dump(Asset);
		}

		return 0;
	}

	FRun Run;

	return Run.Run(FParse::Param(*Params, TEXT("vent")), FParse::Param(*Params, TEXT("shock")));
}
