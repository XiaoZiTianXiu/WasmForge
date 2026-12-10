// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Shared fixtures for the UAFCov_PoseSearch* / UAFCov_Mover* coverage tests.
// Content independent: every fixture is built in code on the engine's SkeletalCube.
//  - transient animation sequences keyed on the cube's child bone
//  - transient Pose Search schemas / databases, indexed synchronously
//  - a UAF System that runs one anim node desc tree through Run Anim Node -> Write System Output
//  - a game world runner hosting that System on a UAFComponent, with per-frame variable capture

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Component/AnimNextComponent.h"
#include "Components/ActorTestSpawner.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Entries/AnimNextVariableEntry.h"
#include "GameFramework/Actor.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/ModuleTaskContext.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/UAFSystemAssetData.h"
#include "Param/ParamType.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "PoseSearch/PoseSearchFeatureChannel_Position.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAFCoverageCommon.h"
#include "UAFTestBlueprintLibrary.h"
#include "UAFTestsUtilities.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Module/TaskRunLocation.h"
#include "Module/UAFWeakSystemReference.h"
#include "Animation/TrajectoryTypes.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Coverage::PoseSearchHarness
{
	// Reflection helpers. Several PoseSearch / UAFPoseSearch USTRUCTs do not export StaticStruct(),
	// so these tests always reach them by path.

	inline const UScriptStruct* FindStruct(const TCHAR* InPath)
	{
		return FindObject<UScriptStruct>(nullptr, InPath);
	}

	inline FAnimNextParamType StructParamType(const TCHAR* InPath, EPropertyBagContainerType InContainer = EPropertyBagContainerType::None)
	{
		return FAnimNextParamType(FAnimNextParamType::EValueType::Struct, InContainer, FindStruct(InPath));
	}

	template<typename T>
	T* StructMember(const UScriptStruct* InStruct, void* InContainer, const TCHAR* InName)
	{
		const FProperty* Property = InStruct ? InStruct->FindPropertyByName(InName) : nullptr;
		return Property ? Property->ContainerPtrToValuePtr<T>(InContainer) : nullptr;
	}

	// Log capture shared by all the coverage tests (UAFCoverageCommon.h)
	using UE::UAF::Coverage::FLogCapture;

	// Animation fixtures

	inline USkeletalMesh* LoadCubeMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	// The cube skeleton has a root and one child; tests key the child bone.
	inline FName ChildBoneName(const USkeleton* InSkeleton)
	{
		const FReferenceSkeleton& RefSkeleton = InSkeleton->GetReferenceSkeleton();
		return RefSkeleton.GetNum() > 1 ? RefSkeleton.GetBoneName(1) : NAME_None;
	}

	// Builds a 30 fps sequence of InNumFrames frames whose child bone sits at RefPose + InOffset(Time).
	// Not RF_Transient: the Pose Search DDC key builder skips transient objects.
	inline UAnimSequence* MakeSequence(USkeleton* InSkeleton, const TCHAR* InBaseName, int32 InNumFrames, bool bInLoop, TFunctionRef<FVector(float)> InOffset)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), FName(InBaseName)));
		Sequence->SetSkeleton(InSkeleton);

		const FReferenceSkeleton& RefSkeleton = InSkeleton->GetReferenceSkeleton();
		const FName BoneName = ChildBoneName(InSkeleton);
		const FTransform RefTransform = RefSkeleton.GetRefBonePose()[1];

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCovPoseSearch", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(InNumFrames, false);
		Controller.AddBoneCurve(BoneName, false);

		TArray<FVector3f> Positions;
		TArray<FQuat4f> Rotations;
		TArray<FVector3f> Scales;
		for (int32 Key = 0; Key <= InNumFrames; ++Key)
		{
			const float Time = Key / 30.0f;
			Positions.Add(FVector3f(RefTransform.GetTranslation() + InOffset(Time)));
			Rotations.Add(FQuat4f(RefTransform.GetRotation()));
			Scales.Add(FVector3f(RefTransform.GetScale3D()));
		}
		Controller.SetBoneTrackKeys(BoneName, Positions, Rotations, Scales, false);
		// Without NotifyPopulated a stale compression result can be cached under the same DDC key
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		Sequence->bLoop = bInLoop;
		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	// Pose Search fixtures

	inline UPoseSearchSchema* MakeSchema(USkeleton* InSkeleton, int32 InSampleRate = 30)
	{
		UPoseSearchSchema* Schema = NewObject<UPoseSearchSchema>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchSchema::StaticClass(), TEXT("PSS_Cov")));
		Schema->SampleRate = InSampleRate;
		Schema->AddSkeleton(InSkeleton);
		return Schema;
	}

	inline UPoseSearchFeatureChannel_Position* AddPositionChannel(UPoseSearchSchema* InSchema, FName InBone, float InWeight, float InSampleTimeOffset = 0.f)
	{
		UPoseSearchFeatureChannel_Position* Channel = NewObject<UPoseSearchFeatureChannel_Position>(InSchema);
		Channel->Bone.BoneName = InBone;
		Channel->Weight = InWeight;
		Channel->SampleTimeOffset = InSampleTimeOffset;
		InSchema->AddChannel(Channel);
		return Channel;
	}

	// Finalizes the channels (the public route to UPoseSearchSchema::Finalize)
	inline void FinalizeSchema(UPoseSearchSchema* InSchema)
	{
		InSchema->PostEditChange();
	}

	inline UPoseSearchDatabase* MakeDatabase(const UPoseSearchSchema* InSchema, TConstArrayView<UObject*> InAnims, EPoseSearchMode InMode = EPoseSearchMode::BruteForce)
	{
		UPoseSearchDatabase* Database = NewObject<UPoseSearchDatabase>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchDatabase::StaticClass(), TEXT("PSD_Cov")));
		Database->Schema = InSchema;
		Database->PoseSearchMode = InMode;
		for (UObject* Anim : InAnims)
		{
			FPoseSearchDatabaseAnimationAsset Entry;
			Entry.AnimAsset = Anim;
			Database->AddAnimationAsset(Entry);
		}
		return Database;
	}

	inline UE::PoseSearch::EAsyncBuildIndexResult BuildIndex(const UPoseSearchDatabase* InDatabase)
	{
		using namespace UE::PoseSearch;
		return FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(InDatabase, ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
	}

	// UAF anim node desc helpers

	// Creates a desc by struct path (for descs whose StaticStruct is not exported)
	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeDescByPath(const TCHAR* InStructPath)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		if (const UScriptStruct* Struct = FindStruct(InStructPath))
		{
			Desc.InitializeAsScriptStruct(Struct);
		}
		return Desc;
	}

	inline UAnimNextVariableEntry* AddScopedVariable(UUAFSystem* InSystem, const FAnimNextParamType& InType, const TCHAR* InName, const FString& InDefault, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(InSystem, InType, InName, InDefault);
		if (Entry)
		{
			IUAFRigVMVariableInterface* VariableInterface = Entry;
			VariableInterface->SetVariableScope(InScope, false);
		}
		return Entry;
	}

	// Builds a UAF System whose PrePhysics event runs one desc tree through Run Anim Node -> Write System Output.
	// InMakeRootDesc runs after the System exists, so it can add variables and bind desc values to them.
	inline FString BuildRunAnimNodeSystem(TFunctionRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>(UUAFSystem*)> InMakeRootDesc, UUAFSystem*& OutSystem)
	{
		UUAFSystem* System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return TEXT("UUAFSystem creation failed");
		}

		UUAFSystem_EditorData* SystemED = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(SystemED);
		if (ClientHost == nullptr)
		{
			return TEXT("System editor data has no RigVM client host");
		}
		URigVMGraph* Graph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* EdGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(Graph));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(EdGraph, FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunAnimNode == nullptr)
		{
			return TEXT("Run Anim Node creation failed");
		}

		{
			UE::UAF::FUAFAnimNodeDescEx DescEx;
			DescEx.SetBase(InMakeRootDesc(System));
			FString DefaultValue;
			UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &DescEx, nullptr, nullptr, PPF_None, nullptr);
			URigVMController* Controller = ClientHost->GetController(Graph);
			if (Controller == nullptr || !Controller->SetPinDefaultValue(RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false))
			{
				return TEXT("Setting the AnimNode pin default failed");
			}
		}

		TArray<UEdGraphPin*> WriteFromPins;
		UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(EdGraph, FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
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

	// Game-world host: an actor with the cube SkeletalMeshComponent and a UAFComponent running a System.

	struct FSystemRunner
	{
		FActorTestSpawner Spawner;
		AActor* Actor = nullptr;
		USkeletalMeshComponent* Mesh = nullptr;
		UUAFComponent* Component = nullptr;
		UUAFSystem* System = nullptr;

		// Optional hook: add more components to the actor before the UAF component registers
		FString Start(UUAFSystem* InSystem, TFunctionRef<void(AActor&)> InPreRegister = [](AActor&) {})
		{
			System = InSystem;
			Actor = &Spawner.SpawnActor<AActor>();
			Mesh = NewObject<USkeletalMeshComponent>(Actor, TEXT("CovMesh"));
			Mesh->SetSkeletalMeshAsset(LoadCubeMesh());
			// UAF writes the pose; an animation-driven component rejects the write
			Mesh->bEnableAnimation = false;
			Actor->SetRootComponent(Mesh);
			Actor->AddInstanceComponent(Mesh);
			Mesh->RegisterComponent();

			InPreRegister(*Actor);

			Component = NewObject<UUAFComponent>(Actor, TEXT("CovUAF"));
			Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
			Actor->AddInstanceComponent(Component);
			Component->RegisterComponent();
			static_cast<UActorComponent*>(Component)->Activate();
			if (!Component->GetSystemReference().IsValid())
			{
				return TEXT("UAF component did not register a valid system");
			}
			return FString();
		}

		static FName PrePhysics() { return FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName; }

		// Ticks the world once; InAfterPrePhysics runs inside the System right after its PrePhysics event.
		void Tick(float InDeltaTime, TFunction<void(FAnimNextModuleInstance&)> InAfterPrePhysics = nullptr)
		{
			if (InAfterPrePhysics)
			{
				Component->QueueTask(PrePhysics(), [Fn = MoveTemp(InAfterPrePhysics)](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (FAnimNextModuleInstance* Instance = InContext.GetModuleInstance())
					{
						Fn(*Instance);
					}
				}, UE::UAF::ETaskRunLocation::After);
			}
			// Tick functions run at most once per GFrameCounter value; a latent-free test runs inside one engine frame
			++GFrameCounter;
			Spawner.GetWorld().Tick(LEVELTICK_All, InDeltaTime);
		}

		// Copies a variable of the running System (any scope) out of the instance
		template<typename T>
		static bool CopyVariable(FAnimNextModuleInstance& InInstance, const FAnimNextVariableReference& InVariable, const UScriptStruct* InExpectedStruct, T& OutValue)
		{
			bool bCopied = false;
			InInstance.AccessVariableProperty(InVariable, [&](const FProperty* InProperty, TArrayView<uint8> InMemory)
			{
				const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty);
				if (StructProperty && StructProperty->Struct == InExpectedStruct)
				{
					StructProperty->CopyCompleteValue(&OutValue, InMemory.GetData());
					bCopied = true;
				}
			});
			return bCopied;
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
