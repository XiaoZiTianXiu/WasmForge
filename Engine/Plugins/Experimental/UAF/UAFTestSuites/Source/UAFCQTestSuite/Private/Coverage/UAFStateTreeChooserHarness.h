// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Shared fixtures for the UAFCov_StateTree* and UAFCov_Chooser* coverage tests.
// Everything is transient and content-independent: sequences are authored in memory against the engine
// SkeletalCube, Shared Variables / State Trees / Systems are created through their factories in /Temp packages.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextTest.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Module/UAFWeakSystemReference.h"
#include "Engine/SkeletalMesh.h"
#include "Features/IModularFeatures.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "ISystemOutputAdapter.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/ModuleTaskContext.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "Param/ParamType.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFVariableScope.h"
#include "AnimNode/UAFChooserPlayerNode.h"
#include "Chooser.h"
#include "ChooserParameters.h"
#include "EnumColumn.h"
#include "FloatRangeColumn.h"
#include "ObjectChooser_Asset.h"
#include "UAFAnimChooser.h"
#include "UAFChooserTestTypes.h"

namespace UE::UAF::Coverage::StateTreeChooserHarness
{
	// Feeds the system the SkeletalCube so the output component builds a reference pose; without a bound
	// adapter Run Anim Node bails before evaluating the tree.
	struct FCoverageOutputAdapter : public UE::UAF::ISystemOutputAdapter
	{
		USkeletalMesh* SkeletalMesh = nullptr;

		virtual FInputData GetInputData() const override
		{
			return FInputData(SkeletalMesh, /*LOD=*/0);
		}
		virtual void SignalOutputWritten(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
		virtual void SignalOutputFinalized(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
	};

	inline USkeletalMesh* LoadCube()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	// The default sequencer-backed data model evaluates hand-authored transient sequences as reference pose; the
	// legacy direct-track model evaluates authored keys/curves. Same approach as NotifyHandlerTests.
	struct FScopedLegacyAnimDataModel final
	{
		TArray<UE::Anim::DataModel::IAnimationDataModels*> SuspendedFeatures;

		FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			SuspendedFeatures = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(FeatureName);
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.UnregisterModularFeature(FeatureName, Feature);
			}
		}
		~FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.RegisterModularFeature(FeatureName, Feature);
			}
		}
	};

	// Name of the float curve every test sequence carries; its constant value identifies the sequence in the output pose
	// and, under a cross-fade, gives the blend weight directly (A=0, B=1 -> output == weight of B).
	inline FName MarkerCurveName()
	{
		static const FName Name(TEXT("CovMarker"));
		return Name;
	}

	// Name of the ramp curve every test sequence carries: its value equals the sequence time in seconds.
	inline FName TimeCurveName()
	{
		static const FName Name(TEXT("CovTime"));
		return Name;
	}

	// Transient sequence of InDuration seconds carrying a constant MarkerCurveName() curve of InMarkerValue and a
	// TimeCurveName() ramp (value == playback time).
	inline UAnimSequence* MakeMarkerSequence(USkeleton* InSkeleton, float InDuration, float InMarkerValue, bool bInLoop, int32 InFps = 30)
	{
		const FScopedLegacyAnimDataModel ScopedLegacyModel;

		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);
		Sequence->bLoop = bInLoop;

		const int32 NumFrames = FMath::Max(1, FMath::RoundToInt(InDuration * InFps));
		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCovHarness", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(InFps, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);

		const FAnimationCurveIdentifier CurveId(MarkerCurveName(), ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(CurveId, 0x00000004, false);
		TArray<FRichCurveKey> Keys;
		Keys.Add(FRichCurveKey(0.0f, InMarkerValue));
		Keys.Add(FRichCurveKey(static_cast<float>(NumFrames) / static_cast<float>(InFps), InMarkerValue));
		Controller.SetCurveKeys(CurveId, Keys, false);

		const FAnimationCurveIdentifier TimeCurveId(TimeCurveName(), ERawCurveTrackTypes::RCT_Float);
		Controller.AddCurve(TimeCurveId, 0x00000004, false);
		const float EndTime = static_cast<float>(NumFrames) / static_cast<float>(InFps);
		TArray<FRichCurveKey> TimeKeys;
		FRichCurveKey& Start = TimeKeys.Add_GetRef(FRichCurveKey(0.0f, 0.0f));
		Start.InterpMode = RCIM_Linear;
		FRichCurveKey& End = TimeKeys.Add_GetRef(FRichCurveKey(EndTime, EndTime));
		End.InterpMode = RCIM_Linear;
		Controller.SetCurveKeys(TimeCurveId, TimeKeys, false);

		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayerDesc(UAnimSequence* InSequence,
		UE::UAF::EAnimAssetLoopMode InLoopMode = UE::UAF::EAnimAssetLoopMode::Auto)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		UE::UAF::FUAFSequencePlayerNodeDesc& Desc = DescStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
		Desc.Sequence = InSequence;
		Desc.LoopMode = InLoopMode;
		return DescStruct;
	}

	// Linear simple cross-fade of InDuration seconds.
	inline TInstancedStruct<UE::UAF::FUAFTransitionDesc> MakeLinearTransition(float InDuration)
	{
		TInstancedStruct<UE::UAF::FUAFTransitionDesc> Transition;
		Transition.InitializeAs<UE::UAF::FUAFSimpleTransitionDesc>();
		UE::UAF::FUAFSimpleTransitionDesc& Simple = Transition.GetMutable<UE::UAF::FUAFSimpleTransitionDesc>();
		Simple.Duration = InDuration;
		Simple.BlendOption = FBindableEnum(EAlphaBlendOption::Linear);
		return Transition;
	}

	inline UUAFSharedVariables* CreateSharedVariables(const TCHAR* InName)
	{
		return Cast<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSharedVariablesFactory>(GetTransientPackage()), UUAFSharedVariables::StaticClass(), InName));
	}

	inline bool AddVar(UUAFRigVMAsset* InAsset, const TCHAR* InName, const FAnimNextParamType& InType, const TCHAR* InDefault,
		EUAFVariableScope InScope = EUAFVariableScope::Internal)
	{
		IUAFRigVMVariableInterface* Variable = UAFTestsUtilities::AddVariable(InAsset, InType, InName, InDefault);
		return Variable != nullptr && Variable->SetVariableScope(InScope);
	}

	// Builds a transient System running InRootDesc through Run Anim Node -> Write System Output, with InSV imported
	// so the System and the tree share its variables. Returns an error description, empty on success.
	inline FString BuildSystem(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InRootDesc, UUAFSharedVariables* InSV, UUAFSystem*& OutSystem)
	{
		OutSystem = nullptr;
		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return TEXT("UUAFSystem creation failed");
		}
		if (InSV != nullptr && UAFTestsUtilities::AddSharedVariables(System, InSV) == nullptr)
		{
			return TEXT("Importing the shared variables into the system failed");
		}

		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		if (ClientHost == nullptr)
		{
			return TEXT("System editor data has no RigVM client host");
		}
		URigVMGraph* RigVMGraph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* ParentGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(RigVMGraph));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunAnimNode == nullptr)
		{
			return TEXT("Run Anim Node creation failed");
		}

		{
			UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
			AnimNodeDescEx.SetBase(InRootDesc);
			FString DefaultValue;
			UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
			URigVMController* Controller = ClientHost->GetController(RigVMGraph);
			if (Controller == nullptr || !Controller->SetPinDefaultValue(
				RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false))
			{
				return TEXT("Setting the AnimNode pin default failed");
			}
		}

		TArray<UEdGraphPin*> WriteFromPins;
		UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
		if (WriteNode == nullptr)
		{
			return TEXT("Write System Output node creation failed");
		}

		if (!UAFTestsUtilities::AddLink(System, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System, RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"), WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System, RunAnimNode->GetFName().ToString() + TEXT(".Result"), WriteNode->GetFName().ToString() + TEXT(".Value")))
		{
			return TEXT("Graph link creation failed");
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);

		OutSystem = System;
		return FString();
	}

	// ---- Chooser table builders (shared by the State Tree and Chooser coverage tests) ----

	inline FAnimNextParamType GaitType()
	{
		return FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EUAFGait>());
	}

	inline UUAFAnimChooserTable* NewChooserTable()
	{
		UUAFAnimChooserTable* Table = NewObject<UUAFAnimChooserTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Table->Version = UChooserTable::CurrentVersion;
		return Table;
	}

	// Distinct transient objects used as row results when the result identity is all a test needs.
	inline UObject* NewResultMarker()
	{
		return NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	}

	inline int32 AddAssetRow(UChooserTable* InTable, UObject* InAsset, bool bInDisabled = false)
	{
		FInstancedStruct& Row = InTable->ResultsStructs.AddDefaulted_GetRef();
		Row.InitializeAs(FAssetChooser::StaticStruct());
		Row.GetMutable<FAssetChooser>().Asset = InAsset;
		InTable->DisabledRows.Add(bInDisabled);
		return InTable->ResultsStructs.Num() - 1;
	}

	inline void SetFallbackAsset(UChooserTable* InTable, UObject* InAsset)
	{
		InTable->FallbackResult.InitializeAs(FAssetChooser::StaticStruct());
		InTable->FallbackResult.GetMutable<FAssetChooser>().Asset = InAsset;
	}

	template<typename ColumnType>
	ColumnType& AddColumn(UChooserTable* InTable)
	{
		FInstancedStruct& Column = InTable->ColumnsStructs.AddDefaulted_GetRef();
		Column.InitializeAs(ColumnType::StaticStruct());
		return Column.GetMutable<ColumnType>();
	}

	// A UAF "Anim Param" chooser parameter bound to InOwner.InVariable.
	template<typename ParamType>
	FInstancedStruct MakeAnimParam(const UObject* InOwner, FName InVariable)
	{
		FInstancedStruct Param;
		Param.InitializeAs(ParamType::StaticStruct());
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariable, InOwner);
		Param.GetMutable<ParamType>().Value.SetBinding(Binding);
		return Param;
	}

	// A Chooser struct property binding to InContextIndex.InProperty.
	template<typename ParamType>
	FInstancedStruct MakeContextParam(int32 InContextIndex, FName InProperty)
	{
		FInstancedStruct Param;
		Param.InitializeAs(ParamType::StaticStruct());
		ParamType& Typed = Param.GetMutable<ParamType>();
		Typed.Binding.ContextIndex = InContextIndex;
		Typed.Binding.PropertyBindingChain = { InProperty };
		return Param;
	}

	inline FChooserFloatRangeRowData Range(float InMin, float InMax, bool bInNoMin = false, bool bInNoMax = false)
	{
		FChooserFloatRangeRowData Data;
		Data.Min = InMin;
		Data.Max = InMax;
		Data.bNoMin = bInNoMin;
		Data.bNoMax = bInNoMax;
		return Data;
	}

	inline FChooserEnumRowData EnumCell(EUAFGait InValue, EEnumColumnCellValueComparison InComparison = EEnumColumnCellValueComparison::MatchEqual)
	{
		FChooserEnumRowData Data;
		Data.Value = static_cast<uint8>(InValue);
		Data.Comparison = InComparison;
		return Data;
	}

	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeChooserPlayerDesc(UUAFAnimChooserTable* InTable, EChooserEvaluationFrequency InFrequency, float InBlendTime)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::Chooser::FUAFChooserPlayerNodeDesc>();
		UE::UAF::Chooser::FUAFChooserPlayerNodeDesc& Player = Desc.GetMutable<UE::UAF::Chooser::FUAFChooserPlayerNodeDesc>();
		Player.Chooser = InTable;
		Player.EvaluationFrequency = InFrequency;
		Player.Transition = MakeLinearTransition(InBlendTime);
		return Desc;
	}

	// Runs a System on a real UUAFComponent in a transient game world with fixed delta-time World ticks. FSystemReference's
	// direct-drive seams are friend-gated, so everything here goes through public API: the component's weak system
	// reference for output-pose reads and QueueTask (any variable scope) for writes and per-frame variable snapshots.
	// Not copyable; the world is torn down in the destructor.
	struct FCoverageRunner
	{
		UWorld* World = nullptr;
		AActor* Actor = nullptr;
		USkeletalMeshComponent* MeshComponent = nullptr;
		UUAFComponent* UAFComponent = nullptr;

		struct FWatch
		{
			const UObject* Owner = nullptr;
			FAnimNextVariableReference Ref;
			FAnimNextParamType Type;
			TArray<uint8> Value;
			bool bRead = false;
			// Ticks since the watch was registered whose snapshot did not read the variable
			int32 MissedTicks = 0;
		};
		TMap<FName, TSharedPtr<FWatch>> Watches;

		FCoverageRunner(UUAFSystem* InSystem, USkeletalMesh* InMesh)
		{
			Error = Start(InSystem, InMesh);
		}
		FCoverageRunner(const FCoverageRunner&) = delete;
		FCoverageRunner& operator=(const FCoverageRunner&) = delete;
		~FCoverageRunner()
		{
			Shutdown();
		}

		FString Error;
		bool IsValid() const { return Error.IsEmpty(); }

		FString Start(UUAFSystem* InSystem, USkeletalMesh* InMesh)
		{
			if (InSystem == nullptr || InMesh == nullptr)
			{
				return TEXT("Null system or mesh");
			}
			World = UWorld::CreateWorld(EWorldType::Game, false, MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UAFCovA3World")));
			if (World == nullptr)
			{
				return TEXT("World creation failed");
			}
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			Actor = World->SpawnActor<AActor>();
			if (Actor == nullptr)
			{
				return TEXT("Actor spawn failed");
			}
			MeshComponent = NewObject<USkeletalMeshComponent>(Actor);
			MeshComponent->SetSkeletalMeshAsset(InMesh);
			// UAF only writes to a mesh that is not driven by its own animation; the mesh must not tick its own pose
			MeshComponent->PrimaryComponentTick.bCanEverTick = false;
			MeshComponent->bEnableAnimation = false;
			Actor->SetRootComponent(MeshComponent);
			Actor->AddInstanceComponent(MeshComponent);
			MeshComponent->RegisterComponent();

			UAFComponent = NewObject<UUAFComponent>(Actor);
			UAFComponent->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
			Actor->AddInstanceComponent(UAFComponent);
			UAFComponent->RegisterComponent();
			static_cast<UActorComponent*>(UAFComponent)->Activate(true);
			if (!UAFComponent->GetSystemReference().IsValid())
			{
				return TEXT("UUAFComponent did not allocate a system");
			}
			return FString();
		}

		void Shutdown()
		{
			if (UAFComponent)
			{
				UAFComponent->UnregisterComponent();
				UAFComponent = nullptr;
			}
			if (MeshComponent)
			{
				MeshComponent->UnregisterComponent();
				MeshComponent = nullptr;
			}
			Actor = nullptr;
			if (World)
			{
				// Destroy the world first so its simulation actors are removed while the world still has a context
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
				World = nullptr;
			}
		}

		// Registers a variable to snapshot right after the PrePhysics event of every following Tick.
		// Watches are keyed (and read back by Get) by name only, so one runner cannot watch same-named variables of two owners.
		template<typename T>
		void Watch(const UObject* InOwner, const TCHAR* InName)
		{
			if (const TSharedPtr<FWatch>* Existing = Watches.Find(FName(InName)))
			{
				ensureMsgf((*Existing)->Owner == InOwner, TEXT("FCoverageRunner::Watch: '%s' is already watched on another owner; Get() reads by name only"), InName);
			}
			TSharedPtr<FWatch> Entry = MakeShared<FWatch>();
			Entry->Owner = InOwner;
			Entry->Ref = FAnimNextVariableReference::FromName(InName, InOwner);
			Entry->Type = FAnimNextParamType::GetType<T>();
			Entry->Value.SetNumZeroed(sizeof(T));
			Watches.Add(FName(InName), Entry);
		}

		void Tick(float InDeltaTime, int32 InCount = 1)
		{
			for (int32 Index = 0; Index < InCount; ++Index)
			{
				TArray<TSharedPtr<FWatch>> Entries;
				Watches.GenerateValueArray(Entries);
				// A snapshot that does not run this tick must not leave an earlier frame's value readable
				for (const TSharedPtr<FWatch>& Entry : Entries)
				{
					Entry->bRead = false;
				}
				if (Entries.Num() > 0)
				{
					UAFComponent->GetSystemReference().QueueTask(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName,
						[Entries](const UE::UAF::FModuleTaskContext& InContext)
						{
							for (const TSharedPtr<FWatch>& Entry : Entries)
							{
								TArrayView<uint8> Out(Entry->Value);
								Entry->bRead = InContext.GetAssetInstance().GetVariable(Entry->Ref, Entry->Type, Out) == EPropertyBagResult::Success;
							}
						}, UE::UAF::ETaskRunLocation::After);
				}
				// Tick functions run at most once per GFrameCounter value and a latent-free test runs inside one engine
				// frame, so advance the counter or every tick after the first is skipped
				++GFrameCounter;
				World->Tick(LEVELTICK_All, InDeltaTime);
				for (const TSharedPtr<FWatch>& Entry : Entries)
				{
					Entry->MissedTicks += Entry->bRead ? 0 : 1;
				}
			}
		}

		// Names of the watches that missed a snapshot on any Tick since they were registered (empty if none did).
		// Tests whose checks would pass on an unread value (a "never happens" check) assert this is empty.
		FString MissedWatches() const
		{
			FString Out;
			for (const TPair<FName, TSharedPtr<FWatch>>& Pair : Watches)
			{
				if (Pair.Value->MissedTicks > 0)
				{
					Out += FString::Printf(TEXT("%s%s (%d ticks)"), Out.IsEmpty() ? TEXT("") : TEXT(", "), *Pair.Key.ToString(), Pair.Value->MissedTicks);
				}
			}
			return Out;
		}

		// Snapshot of a watched variable from the last Tick (InDefault if that Tick did not read it).
		template<typename T>
		T Get(const TCHAR* InName, T InDefault) const
		{
			const TSharedPtr<FWatch>* Entry = Watches.Find(FName(InName));
			if (Entry == nullptr || !(*Entry)->bRead || (*Entry)->Value.Num() < static_cast<int32>(sizeof(T)))
			{
				return InDefault;
			}
			T Value;
			FMemory::Memcpy(&Value, (*Entry)->Value.GetData(), sizeof(T));
			return Value;
		}

		float GetFloat(const TCHAR* InName, float InDefault = -999.0f) const
		{
			return Get<float>(InName, InDefault);
		}

		// Writes a variable (any scope) at the start of the next Tick, before the graph updates.
		template<typename T>
		void Set(const UObject* InOwner, const TCHAR* InName, const T& InValue)
		{
			const FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InName, InOwner);
			UAFComponent->GetSystemReference().QueueTask(NAME_None, [Ref, InValue](const UE::UAF::FModuleTaskContext& InContext)
			{
				InContext.GetAssetInstance().SetVariable(Ref, FAnimNextParamType::GetType<T>(),
					TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(T)));
			}, UE::UAF::ETaskRunLocation::Before);
		}

		// Raw-typed variant (enums).
		void SetRaw(const UObject* InOwner, const TCHAR* InName, const FAnimNextParamType& InType, TArray<uint8> InBytes)
		{
			const FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InName, InOwner);
			UAFComponent->GetSystemReference().QueueTask(NAME_None, [Ref, InType, InBytes](const UE::UAF::FModuleTaskContext& InContext)
			{
				InContext.GetAssetInstance().SetVariable(Ref, InType, TConstArrayView<uint8>(InBytes));
			}, UE::UAF::ETaskRunLocation::Before);
		}

		// Reads a curve off the retained output pose. bOutFound is false when the pose has no such curve.
		float ReadCurve(FName InCurve, bool& bOutFound) const
		{
			float Value = 0.0f;
			bOutFound = false;
			if (UAFComponent == nullptr)
			{
				return Value;
			}
			UAFComponent->GetSystemReference().ReadComponent<FUAFSystemOutputComponent>([&](TConstStructView<FUAFSystemOutputComponent> InView)
			{
				Value = InView.Get().GetCurrentPose().Curves.Get(InCurve, bOutFound);
			});
			return Value;
		}

		float ReadMarker(bool& bOutFound) const
		{
			return ReadCurve(MarkerCurveName(), bOutFound);
		}

		float ReadCurveOr(FName InCurve, float InDefault) const
		{
			bool bFound = false;
			const float Value = ReadCurve(InCurve, bFound);
			return bFound ? Value : InDefault;
		}

		float ReadMarkerOr(float InDefault) const
		{
			return ReadCurveOr(MarkerCurveName(), InDefault);
		}

		float ReadTimeOr(float InDefault) const
		{
			return ReadCurveOr(TimeCurveName(), InDefault);
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
