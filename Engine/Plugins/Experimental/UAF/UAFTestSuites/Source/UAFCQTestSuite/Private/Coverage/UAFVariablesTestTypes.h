// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Shared helpers for the UAFCov_Variables / UAFCov_Systems / UAFCov_Compile coverage tests.
// Header-only (inline) so the unity-built module does not see duplicate definitions.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Entries/AnimNextVariableEntry.h"
#include "GameFramework/Actor.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/ModuleTaskContext.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFModifyCurveNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFOutputVariableReference.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Coverage::VariablesSystems
{
	inline IRigVMClientHost* GetHost(UUAFRigVMAsset* InAsset)
	{
		return Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
	}

	inline URigVMController* GetMainController(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* Host = GetHost(InAsset);
		return Host ? Host->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
	}

	inline void Recompile(UUAFRigVMAsset* InAsset)
	{
		if (IRigVMClientHost* Host = GetHost(InAsset))
		{
			Host->RecompileVM();
		}
	}

	inline EAnimNextRigVMAssetState CompileState(UUAFRigVMAsset* InAsset)
	{
		return UUAFRigVMAssetLibrary::GetCompilationState(InAsset);
	}

	// Creates an asset through a factory class, which may live in a module whose headers are private
	inline UUAFRigVMAsset* CreateAssetWithFactoryClass(UClass* InFactoryClass, const TCHAR* InName)
	{
		if (InFactoryClass == nullptr)
		{
			return nullptr;
		}
		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), InFactoryClass);
		if (Factory == nullptr || Factory->GetSupportedClass() == nullptr)
		{
			return nullptr;
		}
		return Cast<UUAFRigVMAsset>(UAFTestsUtilities::CreateFactoryObject(Factory, Factory->GetSupportedClass(), InName));
	}

	inline UUAFRigVMAsset* CreateAssetWithFactoryPath(const TCHAR* InFactoryClassPath, const TCHAR* InName)
	{
		return CreateAssetWithFactoryClass(FindObject<UClass>(nullptr, InFactoryClassPath), InName);
	}

	inline UUAFSystem* CreateSystem(const TCHAR* InName)
	{
		return Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InName));
	}

	inline UUAFSharedVariables* CreateSharedVariables(const TCHAR* InName)
	{
		return Cast<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), InName));
	}

	// Adds a float variable with the given scope; returns the variable interface or null
	inline IUAFRigVMVariableInterface* AddFloat(UUAFRigVMAsset* InAsset, const TCHAR* InName, const TCHAR* InDefault, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(InAsset, FAnimNextParamType::GetType<float>(), InName, InDefault);
		if (Entry == nullptr)
		{
			return nullptr;
		}
		IUAFRigVMVariableInterface* Variable = Entry;
		if (Variable->GetVariableScope() != InScope && !Variable->SetVariableScope(InScope))
		{
			return nullptr;
		}
		return Variable;
	}

	inline IUAFRigVMVariableInterface* FindVariable(UUAFRigVMAsset* InAsset, const TCHAR* InName)
	{
		return Cast<IUAFRigVMVariableInterface>(UAFTestsUtilities::FindEntryByName(InAsset, InName));
	}

	inline URigVMUnitNode* FindEventNode(URigVMGraph* InGraph, const UScriptStruct* InEventStruct)
	{
		for (URigVMNode* Node : InGraph->GetNodes())
		{
			URigVMUnitNode* Unit = Cast<URigVMUnitNode>(Node);
			if (Unit && Unit->GetScriptStruct() == InEventStruct)
			{
				return Unit;
			}
		}
		return nullptr;
	}

	inline int32 CountUnitNodes(URigVMGraph* InGraph, const UScriptStruct* InStruct)
	{
		int32 Count = 0;
		for (URigVMNode* Node : InGraph->GetNodes())
		{
			const URigVMUnitNode* Unit = Cast<URigVMUnitNode>(Node);
			if (Unit && Unit->GetScriptStruct() == InStruct)
			{
				++Count;
			}
		}
		return Count;
	}

	inline void DeleteAssets(TArray<UObject*>& InOutAssets)
	{
		// Delete in reverse creation order: importers are created after what they import
		for (int32 Index = InOutAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Asset = InOutAssets[Index])
			{
				if (IsValid(Asset))
				{
					ObjectTools::DeleteSingleObject(Asset, /*bPerformReferenceCheck*/ false);
				}
			}
		}
		InOutAssets.Reset();
	}

	// A counter System: PrePhysics does Count = Count + Step; Out = Count.
	// Count is Internal, Out is Output (read through the component), Step is a constant on the Add node.
	struct FCounterSystem
	{
		UUAFSystem* System = nullptr;
		FString AddNodeName;
	};

	// Authors the counter graph into an existing System and compiles it. Returns an error description, empty on success.
	inline FString BuildCounterGraph(UUAFSystem* System, float InStep, FString& OutAddNodeName)
	{
		if (AddFloat(System, TEXT("Count"), TEXT("0.0"), EUAFVariableScope::Internal) == nullptr
			|| AddFloat(System, TEXT("Out"), TEXT("-1.0"), EUAFVariableScope::Output) == nullptr)
		{
			return TEXT("Counter variable creation failed");
		}

		URigVMController* Controller = GetMainController(System);
		if (Controller == nullptr)
		{
			return TEXT("No controller");
		}
		URigVMUnitNode* Event = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		URigVMVariableNode* GetCount = Controller->AddVariableNode(TEXT("Count"), TEXT("float"), nullptr, true, FString(), FVector2D(0, 200), FString(), false);
		URigVMUnitNode* Add = Controller->AddUnitNodeFromStructPath(TEXT("/Script/RigVM.RigVMFunction_MathFloatAdd"), TEXT("Execute"), FVector2D(200, 200), FString(), false);
		URigVMVariableNode* SetCount = Controller->AddVariableNode(TEXT("Count"), TEXT("float"), nullptr, false, FString(), FVector2D(400, 0), FString(), false);
		URigVMVariableNode* SetOut = Controller->AddVariableNode(TEXT("Out"), TEXT("float"), nullptr, false, FString(), FVector2D(600, 0), FString(), false);
		if (!Event || !GetCount || !Add || !SetCount || !SetOut)
		{
			return TEXT("Counter node creation failed");
		}
		const FString AddName = Add->GetName();
		const bool bLinked =
			Controller->SetPinDefaultValue(AddName + TEXT(".B"), FString::SanitizeFloat(InStep), true, false)
			&& Controller->AddLink(GetCount->GetName() + TEXT(".Value"), AddName + TEXT(".A"), false)
			&& Controller->AddLink(AddName + TEXT(".Result"), SetCount->GetName() + TEXT(".Value"), false)
			&& Controller->AddLink(AddName + TEXT(".Result"), SetOut->GetName() + TEXT(".Value"), false)
			&& Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), SetCount->GetName() + TEXT(".ExecuteContext"), false)
			&& Controller->AddLink(SetCount->GetName() + TEXT(".ExecuteContext"), SetOut->GetName() + TEXT(".ExecuteContext"), false);
		if (!bLinked)
		{
			return TEXT("Counter graph linking failed");
		}
		Recompile(System);
		if (CompileState(System) != EAnimNextRigVMAssetState::CompiledWithSuccess)
		{
			return TEXT("Counter system did not compile cleanly");
		}
		OutAddNodeName = AddName;
		return FString();
	}

	inline FString BuildCounterSystem(const TCHAR* InName, float InStep, FCounterSystem& OutCounter)
	{
		UUAFSystem* System = CreateSystem(InName);
		if (System == nullptr)
		{
			return TEXT("System creation failed");
		}
		FString AddName;
		const FString Error = BuildCounterGraph(System, InStep, AddName);
		if (!Error.IsEmpty())
		{
			return Error;
		}
		OutCounter.System = System;
		OutCounter.AddNodeName = AddName;
		return FString();
	}

	inline USkeletalMesh* LoadTestSkeletalMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	inline UAnimSequence* MakeTestSequence(USkeleton* InSkeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);
		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFCovVariables", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(30, false);
		Controller.CloseBracket(false);
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayerDesc(UAnimSequence* InSequence)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		UE::UAF::FUAFSequencePlayerNodeDesc& Desc = DescStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
		Desc.Sequence = InSequence;
		Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
		return DescStruct;
	}

	// Overwrite-mode Modify Curve over InInput, writing InCurveName = InConstant (unless InBinding is set)
	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeModifyCurveDesc(FName InCurveName, float InConstant, const FUAFPropertyBinding* InBinding, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InInput)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<UE::UAF::FUAFModifyCurveNodeDesc>();
		UE::UAF::FUAFModifyCurveNodeDesc& Desc = DescStruct.GetMutable<UE::UAF::FUAFModifyCurveNodeDesc>();
		Desc.ApplyMode = FBindableEnum(UE::UAF::EUAFModifyCurveApplyMode::Overwrite);
		UE::UAF::FUAFModifyCurveParameters& Parameters = Desc.ModifyCurveParameters.AddDefaulted_GetRef();
		Parameters.CurveName = InCurveName;
		Parameters.CurveValue = InConstant;
		if (InBinding)
		{
			FUAFPropertyBinding Binding = *InBinding;
			Parameters.CurveValue.SetBinding(MoveTemp(Binding));
		}
		Desc.Alpha = 1.0f;
		Desc.Input = InInput;
		return DescStruct;
	}

	// Sets the Run Anim Node desc pin of a System built with BuildAnimNodeSystem
	inline bool SetRunAnimNodeDesc(UUAFSystem* InSystem, const FString& InRunNodeName, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc)
	{
		URigVMController* Controller = GetMainController(InSystem);
		if (Controller == nullptr)
		{
			return false;
		}
		UE::UAF::FUAFAnimNodeDescEx DescEx;
		DescEx.SetBase(InDesc);
		FString DefaultValue;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &DescEx, nullptr, nullptr, PPF_None, nullptr);
		return Controller->SetPinDefaultValue(InRunNodeName + TEXT(".AnimNode"), DefaultValue, true, true, false, false);
	}

	// PrePhysics -> Run Anim Node(InDesc) -> Write System Output. Not compiled.
	inline FString BuildAnimNodeSystem(UUAFSystem* InSystem, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc, FString& OutRunNodeName)
	{
		URigVMController* Controller = GetMainController(InSystem);
		if (Controller == nullptr)
		{
			return TEXT("No controller");
		}
		URigVMUnitNode* Run = Controller->AddUnitNodeFromStructPath(FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), TEXT("Execute"), FVector2D(200, 0), FString(), false);
		URigVMUnitNode* Write = Controller->AddUnitNodeFromStructPath(FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), TEXT("Execute"), FVector2D(600, 0), FString(), false);
		URigVMUnitNode* Event = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		if (!Run || !Write || !Event)
		{
			return TEXT("Anim node graph creation failed");
		}
		OutRunNodeName = Run->GetName();
		if (!SetRunAnimNodeDesc(InSystem, OutRunNodeName, InDesc))
		{
			return TEXT("Setting the AnimNode pin default failed");
		}
		const bool bLinked =
			Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), OutRunNodeName + TEXT(".ExecuteContext"), false)
			&& Controller->AddLink(OutRunNodeName + TEXT(".ExecuteContext"), Write->GetName() + TEXT(".ExecuteContext"), false)
			&& Controller->AddLink(OutRunNodeName + TEXT(".Result"), Write->GetName() + TEXT(".Value"), false);
		return bLinked ? FString() : TEXT("Anim node graph linking failed");
	}

	// A transient game world that ticks its tick functions, as UAF systems do in PIE/game
	struct FCoverageGameWorld
	{
		UWorld* World = nullptr;

		bool Create(const TCHAR* InName, EWorldType::Type InType = EWorldType::Game)
		{
			World = UWorld::CreateWorld(InType, false, InName);
			if (World == nullptr)
			{
				return false;
			}
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(InType);
			WorldContext.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			return true;
		}

		void Tick(int32 InFrames, float InDeltaTime = UE::UAF::Coverage::DefaultTickDelta) const
		{
			for (int32 Frame = 0; Frame < InFrames; ++Frame)
			{
				// Tick functions run at most once per GFrameCounter value (FTickFunction::QueueTickFunction), and the
				// whole test body runs inside one engine frame - advance the counter so every World->Tick is a new frame.
				++GFrameCounter;
				World->Tick(LEVELTICK_All, InDeltaTime);
			}
		}

		void Destroy()
		{
			if (World)
			{
				// Destroy the world first so its simulation actors are removed while the world still has a context
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
				World = nullptr;
			}
		}
	};

	// Spawns an actor with (optionally) a SkeletalCube mesh and a UAF component running InSystem
	inline UUAFComponent* SpawnUAFActor(UWorld* InWorld, UUAFSystem* InSystem, bool bInWithMesh, AActor*& OutActor)
	{
		OutActor = InWorld->SpawnActor<AActor>();
		if (OutActor == nullptr)
		{
			return nullptr;
		}
		if (bInWithMesh)
		{
			USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(OutActor, TEXT("Mesh"));
			Mesh->SetSkeletalMesh(LoadTestSkeletalMesh());
			Mesh->bEnableAnimation = false;	// UAF writes the pose; an anim-BP-driven component rejects the write
			OutActor->SetRootComponent(Mesh);
			OutActor->AddInstanceComponent(Mesh);
			Mesh->RegisterComponent();
		}
		UUAFComponent* Component = NewObject<UUAFComponent>(OutActor, TEXT("UAF"));
		Component->SetAsset(TInstancedStruct<FUAFSystemFactoryAsset>::Make<FUAFSystemFactoryAsset_System>(InSystem));
		OutActor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		static_cast<UActorComponent*>(Component)->Activate();
		return Component;
	}

	// Reads the published Output float, -1000 when unavailable
	inline float ReadOutputFloat(UUAFComponent* InComponent, const TCHAR* InName, const UObject* InProvider)
	{
		float Value = -1000.0f;
		if (!InComponent->GetOutputVariable(FUAFOutputVariableReference::FromName(InName, InProvider), Value))
		{
			return -1000.0f;
		}
		return Value;
	}

	// Queues a task that reads a curve off the system output pose, then ticks one frame to run it
	inline void ReadOutputCurve(UUAFComponent* InComponent, const FCoverageGameWorld& InWorld, FName InCurveName, float& OutValue, bool& bOutFound, bool& bOutTaskRan)
	{
		struct FResult
		{
			float Value = 0.0f;
			bool bFound = false;
			bool bRan = false;
		};
		TSharedRef<FResult> Result = MakeShared<FResult>();
		InComponent->QueueTask(NAME_None, [Result, InCurveName](const UE::UAF::FModuleTaskContext& InContext)
		{
			Result->bRan = true;
			InContext.TryAccessComponent<FUAFSystemOutputComponent>([Result, InCurveName](FUAFSystemOutputComponent& InOutput)
			{
				Result->Value = InOutput.GetCurrentPose().Curves.Get(InCurveName, Result->bFound);
			});
		}, UE::UAF::ETaskRunLocation::Before);
		InWorld.Tick(1);
		OutValue = Result->Value;
		bOutFound = Result->bFound;
		bOutTaskRan = Result->bRan;
	}
}

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
