// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextTest.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Engine/SkeletalMesh.h"
#include "AnimNode/RigUnit_UAFGetScaledDeltaTime.h"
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
#include "ObjectTools.h"
#include "Param/ParamType.h"
#include "RigVMFunctions/Animation/RigVMFunction_GetDeltaTime.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodes/UAFBlendLayerNode.h"
#include "UAF/AnimNodes/UAFModifyCurveNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UObject/UObjectGlobals.h"
#include "UncookedOnlyUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "Variables/UAFInputVariableContext.h"

namespace UE::UAF::Tests::AnimNodeEval
{
	// Minimal ISystemOutputAdapter feeding the system a SkeletalMesh so FUAFSystemOutputComponent can
	// populate its RefPose; without a bound adapter RunAnimNode_v2 bails before evaluating the tree.
	struct FStubOutputAdapter : public UE::UAF::ISystemOutputAdapter
	{
		USkeletalMesh* SkeletalMesh = nullptr;

		virtual FInputData GetInputData() const override
		{
			return FInputData(SkeletalMesh, /*LOD=*/0);
		}
		virtual void SignalOutputWritten(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
		virtual void SignalOutputFinalized(const UE::UAF::FModuleTaskContext& /*InContext*/) override {}
	};

	// The engine's stock SkeletalCube has real LOD render data, so RefPose generation yields a
	// non-empty bone set and the evaluated pose survives conversion to the output component.
	static USkeletalMesh* LoadTestSkeletalMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}

	static UAnimSequence* MakeTestSequence(USkeleton* InSkeleton)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(InSkeleton);

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("UAFAnimNodeEvalTest", "InitSequence", "InitSequence"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(30, false);
		Controller.CloseBracket(false);
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}

	// Builds a transient UUAFSystem that runs a root desc through Run Anim Node -> Write System Output.
	// InMakeRootDesc receives the system before the desc is baked into the pin default, so descs can
	// reference variables added to the system (e.g. for bindable-value bindings).
	// Returns an error description on setup failure, empty on success. OutSystem is set as soon as the system
	// exists, even if a later setup step fails, so the caller can always delete it.
	static FString BuildAnimNodeTestSystem(TFunctionRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>(UUAFSystem*)> InMakeRootDesc, UUAFSystem*& OutSystem)
	{
		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		if (SkeletalMesh == nullptr || SkeletalMesh->GetSkeleton() == nullptr)
		{
			return TEXT("SkeletalCube mesh/skeleton failed to load");
		}

		UUAFSystem* System = Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return TEXT("UUAFSystem creation failed");
		}
		OutSystem = System;

		UUAFSystem_EditorData* SystemED = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(SystemED);
		if (SystemClientHost == nullptr)
		{
			return TEXT("System editor data has no RigVM client host");
		}
		URigVMGraph* SystemRigVMGraph = SystemClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* SystemParentGraph = Cast<UEdGraph>(SystemClientHost->GetEditorObjectForRigVMGraph(SystemRigVMGraph));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunAnimNode == nullptr)
		{
			return TEXT("Run Anim Node creation failed");
		}

		{
			UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
			AnimNodeDescEx.SetBase(InMakeRootDesc(System));
			FString DefaultValue;
			UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
			URigVMController* SystemController = SystemClientHost->GetController(SystemRigVMGraph);
			if (SystemController == nullptr || !SystemController->SetPinDefaultValue(
				RunAnimNode->GetFName().ToString() + TEXT(".AnimNode"), DefaultValue, true, true, false, false))
			{
				return TEXT("Setting the AnimNode pin default failed");
			}
		}

		// Write System Output so the output component retains this frame's pose (and its curves) for the read
		TArray<UEdGraphPin*> WriteFromPins;
		UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(SystemParentGraph,
			FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
		if (WriteNode == nullptr)
		{
			return TEXT("Write System Output node creation failed");
		}

		if (!UAFTestsUtilities::AddLink(System,
				TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"),
				RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System,
				RunAnimNode->GetFName().ToString() + TEXT(".ExecuteContext"),
				WriteNode->GetFName().ToString() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::AddLink(System,
				RunAnimNode->GetFName().ToString() + TEXT(".Result"),
				WriteNode->GetFName().ToString() + TEXT(".Value")))
		{
			return TEXT("Graph link creation failed");
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		return FString();
	}

	static FString BuildAnimNodeTestSystem(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InRootDesc, UUAFSystem*& OutSystem)
	{
		return BuildAnimNodeTestSystem([&InRootDesc](UUAFSystem*) { return InRootDesc; }, OutSystem);
	}

	// Builds a ModifyCurve desc with a single curve entry over the supplied input
	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeModifyCurveDesc(
		UE::UAF::EUAFModifyCurveApplyMode InApplyMode, FName InCurveName, float InCurveValue, float InAlpha,
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InInput)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<UE::UAF::FUAFModifyCurveNodeDesc>();
		UE::UAF::FUAFModifyCurveNodeDesc& Desc = DescStruct.GetMutable<UE::UAF::FUAFModifyCurveNodeDesc>();
		Desc.ApplyMode = FBindableEnum(InApplyMode);
		UE::UAF::FUAFModifyCurveParameters& Parameters = Desc.ModifyCurveParameters.AddDefaulted_GetRef();
		Parameters.CurveName = InCurveName;
		Parameters.CurveValue = InCurveValue;
		Desc.Alpha = InAlpha;
		Desc.Input = InInput;
		return DescStruct;
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayerDesc(UAnimSequence* InSequence)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> DescStruct;
		DescStruct.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		UE::UAF::FUAFSequencePlayerNodeDesc& Desc = DescStruct.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>();
		Desc.Sequence = InSequence;
		Desc.LoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop;
		return DescStruct;
	}

	// Creates an anim tree that plays InRootDesc.
	// The tree is compiled before its desc is set, so its instance gets its own RigVM entry and calls from it cross into the System.
	static UE::UAF::UUAFAnimTree* CreateCompiledAnimTree(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InRootDesc)
	{
		UE::UAF::UUAFAnimTree* AnimTree = Cast<UE::UAF::UUAFAnimTree>(UUAFTestBlueprintLibrary::CreateAsset(
			LoadClass<UFactory>(nullptr, TEXT("/Script/UAFAnimNodeEditor.UAFAnimTreeAssetFactory")), NAME_None));
		if (AnimTree == nullptr)
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(AnimTree);
		if (AnimTree->GetRigVM() == nullptr)
		{
			return nullptr;
		}

		AnimTree->NodeDesc = UE::UAF::FUAFAnimNodeDescEx::Make(InRootDesc, {});
		return AnimTree;
	}

	// Sets InVariableName on InSystem to Delta Time after Write System Output, so it reads the delta once the anim graph has updated
	static bool AddDeltaTimeWriteAfterRunAnimNode(UUAFSystem* InSystem, FName InVariableName)
	{
		URigVMController* Controller = UUAFRigVMAssetLibrary::GetControllerByName(InSystem, TEXT("RigVMGraph"));
		if (Controller == nullptr)
		{
			return false;
		}
		URigVMGraph* Graph = Controller->GetGraph();

		const URigVMNode* WriteNode = nullptr;
		for (const URigVMNode* Node : Graph->GetNodes())
		{
			const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(Node);
			if (UnitNode != nullptr && UnitNode->GetScriptStruct() == FRigUnit_UAFWriteSystemOutput::StaticStruct())
			{
				WriteNode = UnitNode;
				break;
			}
		}

		URigVMVariableNode* SetNode = Controller->AddVariableNode(InVariableName, TEXT("float"), nullptr, /*bIsGetter=*/ false, FString(),
			FVector2D(800.0, 0.0), FString(), false);
		URigVMUnitNode* DeltaTimeNode = Controller->AddUnitNode(FRigVMFunction_GetDeltaTime::StaticStruct(), TEXT("Execute"), FVector2D(600.0, 200.0),
			FString(), false);
		if (WriteNode == nullptr || SetNode == nullptr || DeltaTimeNode == nullptr
			|| !UAFTestsUtilities::LinkPinsInGraph(InSystem, Graph, WriteNode->GetName() + TEXT(".ExecuteContext"),
				SetNode->GetName() + TEXT(".ExecuteContext"))
			|| !UAFTestsUtilities::LinkPinsInGraph(InSystem, Graph, DeltaTimeNode->GetName() + TEXT(".Result"), SetNode->GetName() + TEXT(".Value")))
		{
			return false;
		}

		UUAFRigVMAssetLibrary::RecompileVM(InSystem);
		return true;
	}
}

// End-to-end evaluation coverage for UAF anim nodes: a small node tree evaluates through
// Run Anim Node -> Write System Output and results are asserted on the retained output pose.
// One test class for all nodes, because the FSystemReference / FUAFSystemOutputComponent test
// seams are exposed through friendship with this class - new node tests should be added here
// rather than friending another class into those headers.
//
// ModifyCurve: the test skeleton has no bound curve set, so these paths exercise the op's
// unbound-curve write and read-modify-write.
TEST_CLASS(FUAFAnimNodeEvalCQTests, "Animation.UAF.AnimNode")
{
	// BuildAnimNodeTestSystem creates a standalone System, so garbage collection alone never frees it
	TArray<UObject*> CreatedAssets;

	AFTER_EACH()
	{
		// Resetting a system reference only queues its pooled instance for release, and that instance keeps the System
		// referenced until the queue is flushed. Garbage collection flushes it first, so the delete below succeeds.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			ObjectTools::DeleteSingleObject(CreatedAssets[Index]);
		}
		CreatedAssets.Reset();
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// Runs the system for a few frames with a stub output adapter and reads InCurveName off the
	// retained output pose. Lives on the test class because FSystemReference and
	// FUAFSystemOutputComponent expose their test seams through friendship with it.
	FString RunAndReadCurve(UUAFSystem* InSystem, USkeletalMesh* InSkeletalMesh, FName InCurveName, float& OutValue, bool& bOutFound)
	{
		bOutFound = false;
		OutValue = 0.0f;
		return RunSystem(InSystem, InSkeletalMesh, /*NumFrames=*/ 3, [&](const UE::UAF::FSystemReference& InSystemRef)
		{
			InSystemRef.ReadComponent<FUAFSystemOutputComponent>(
				[&](TConstStructView<FUAFSystemOutputComponent> InView)
				{
					OutValue = InView.Get().GetCurrentPose().Curves.Get(InCurveName, bOutFound);
				});
		});
	}

	// Runs InNumFrames PrePhysics frames with a stub output adapter, then passes the system to InRead before tearing it down
	FString RunSystem(UUAFSystem* InSystem, USkeletalMesh* InSkeletalMesh, int32 InNumFrames,
		TFunctionRef<void(const UE::UAF::FSystemReference&)> InRead)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		UWorld* World = UE::UAF::Tests::FUtils::GetWorld();
		if (World == nullptr)
		{
			return TEXT("No test world");
		}
		UE::UAF::FSystemReference SystemRef(FUAFSystemFactoryAsset_System(InSystem), World, EAnimNextModuleInitMethod::None, UE::UAF::FUAFInputVariableContext::Create());
		if (!SystemRef.IsValid())
		{
			return TEXT("System reference creation failed");
		}

		FStubOutputAdapter Adapter;
		Adapter.SkeletalMesh = InSkeletalMesh;
		SystemRef.QueueTask([&Adapter](const UE::UAF::FModuleTaskContext& InCtx)
		{
			InCtx.AccessComponent<FUAFSystemOutputComponent>([&Adapter](FUAFSystemOutputComponent& InOutputComp)
			{
				InOutputComp.BindSystemOutputAdapter(Adapter);
			});
		});

		const FName PrePhysics = FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName;
		for (int32 Step = 0; Step < InNumFrames; ++Step)
		{
			SystemRef.RunEvent(PrePhysics, 0.1f);
		}

		InRead(SystemRef);

		SystemRef.Reset();
		return FString();
	}

	// Blend with full alpha replaces (here: introduces) the curve on the flowing pose
	TEST_METHOD(ModifyCurve_Blend_WritesCurveToOutputPose)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		UAnimSequence* Sequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		ASSERT_THAT(IsNotNull(Sequence));

		const FName TestCurveName(TEXT("TestCurve"));
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree = MakeModifyCurveDesc(
			UE::UAF::EUAFModifyCurveApplyMode::Overwrite, TestCurveName, 0.5f, /*Alpha=*/1.0f,
			MakeSequencePlayerDesc(Sequence));

		UUAFSystem* System = nullptr;
		FString Error = BuildAnimNodeTestSystem(Tree, System);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		ASSERT_THAT(AreEqual(FString(), Error));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		Error = RunAndReadCurve(System, SkeletalMesh, TestCurveName, CurveValue, bCurveFound);
		ASSERT_THAT(AreEqual(FString(), Error));

		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(0.5f, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	// Add over an inner Blend proves the op reads back a curve it wrote earlier in the tree
	// (unbound read-modify-write) and applies the additive mode on top
	TEST_METHOD(ModifyCurve_Add_AccumulatesOverInnerBlend)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		UAnimSequence* Sequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		ASSERT_THAT(IsNotNull(Sequence));

		const FName TestCurveName(TEXT("TestCurve"));
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> InnerBlend = MakeModifyCurveDesc(
			UE::UAF::EUAFModifyCurveApplyMode::Overwrite, TestCurveName, 0.5f, /*Alpha=*/1.0f,
			MakeSequencePlayerDesc(Sequence));
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree = MakeModifyCurveDesc(
			UE::UAF::EUAFModifyCurveApplyMode::Add, TestCurveName, 0.25f, /*Alpha=*/1.0f,
			InnerBlend);

		UUAFSystem* System = nullptr;
		FString Error = BuildAnimNodeTestSystem(Tree, System);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		ASSERT_THAT(AreEqual(FString(), Error));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		Error = RunAndReadCurve(System, SkeletalMesh, TestCurveName, CurveValue, bCurveFound);
		ASSERT_THAT(AreEqual(FString(), Error));

		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(0.75f, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	// Scale at half alpha proves the multiplicative mode and the alpha lerp in one pass: the
	// inner Blend writes 0.8, scaling by 0.5 targets 0.4, and alpha 0.5 lands halfway at 0.6
	TEST_METHOD(ModifyCurve_Scale_LerpsTowardScaledValueByAlpha)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		UAnimSequence* Sequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		ASSERT_THAT(IsNotNull(Sequence));

		const FName TestCurveName(TEXT("TestCurve"));
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> InnerBlend = MakeModifyCurveDesc(
			UE::UAF::EUAFModifyCurveApplyMode::Overwrite, TestCurveName, 0.8f, /*Alpha=*/1.0f,
			MakeSequencePlayerDesc(Sequence));
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree = MakeModifyCurveDesc(
			UE::UAF::EUAFModifyCurveApplyMode::Scale, TestCurveName, 0.5f, /*Alpha=*/0.5f,
			InnerBlend);

		UUAFSystem* System = nullptr;
		FString Error = BuildAnimNodeTestSystem(Tree, System);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		ASSERT_THAT(AreEqual(FString(), Error));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		Error = RunAndReadCurve(System, SkeletalMesh, TestCurveName, CurveValue, bCurveFound);
		ASSERT_THAT(AreEqual(FString(), Error));

		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(0.6f, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	// A variable-bound CurveValue must resolve from the system's variables: the constant is a
	// sentinel 0.25 so a binding that silently falls back to it fails the 0.75 assertion
	TEST_METHOD(ModifyCurve_BoundCurveValue_ResolvesFromVariable)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		UAnimSequence* Sequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		ASSERT_THAT(IsNotNull(Sequence));

		const FName TestCurveName(TEXT("TestCurve"));

		UUAFSystem* System = nullptr;
		FString Error = BuildAnimNodeTestSystem(
			[&](UUAFSystem* InSystem) -> TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>
			{
				UAFTestsUtilities::AddVariable(InSystem, FAnimNextParamType::GetType<float>(), TEXT("CurveValueVar"), TEXT("0.75"));

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree = MakeModifyCurveDesc(
					UE::UAF::EUAFModifyCurveApplyMode::Overwrite, TestCurveName, /*sentinel constant*/0.25f, /*Alpha=*/1.0f,
					MakeSequencePlayerDesc(Sequence));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("CurveValueVar"), InSystem);
				Tree.GetMutable<UE::UAF::FUAFModifyCurveNodeDesc>().ModifyCurveParameters[0].CurveValue.SetBinding(MoveTemp(Binding));
				return Tree;
			},
			System);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		ASSERT_THAT(AreEqual(FString(), Error));

		float CurveValue = 0.0f;
		bool bCurveFound = false;
		Error = RunAndReadCurve(System, SkeletalMesh, TestCurveName, CurveValue, bCurveFound);
		ASSERT_THAT(AreEqual(FString(), Error));

		ASSERT_THAT(IsTrue(bCurveFound));
		ASSERT_THAT(IsNear(0.75f, CurveValue, UE_KINDA_SMALL_NUMBER));
	}

	// QMetry Test Case:  UE-TC-19393
	TEST_METHOD(RunAnimNode_BlendLayer_CompilesWithBaseAndLayerInputs)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(SkeletalMesh));
		UAnimSequence* BaseSequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		UAnimSequence* LayerSequence = MakeTestSequence(SkeletalMesh->GetSkeleton());
		ASSERT_THAT(IsNotNull(BaseSequence));
		ASSERT_THAT(IsNotNull(LayerSequence));

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree;
		Tree.InitializeAs<UE::UAF::FUAFBlendLayerNodeDesc>();
		UE::UAF::FUAFBlendLayerNodeDesc& BlendLayer = Tree.GetMutable<UE::UAF::FUAFBlendLayerNodeDesc>();
		BlendLayer.BaseNode.Build(MakeSequencePlayerDesc(BaseSequence), {});
		BlendLayer.LayerNode.Build(MakeSequencePlayerDesc(LayerSequence), {});
		BlendLayer.LayerNodeWeight = 0.5f;

		UUAFSystem* System = nullptr;
		const FString Error = BuildAnimNodeTestSystem(Tree, System);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		ASSERT_THAT(AreEqual(FString(), Error));
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System),
			TEXT("Run Anim Node with Blend Layer compiles with no warnings or errors")));
	}

	// The results of RunAnimTreeWithSystemFunctionBinding
	struct FSystemFunctionBindingResult
	{
		float CurveValue = 0.0f;
		bool bCurveFound = false;
		float ObservedDelta = -2.0f;
		EPropertyBagResult ReadResult = EPropertyBagResult::PropertyNotFound;
	};

	// Runs an anim tree whose Modify Curve node binds its value to the System function GetFrameDelta, under Scale Play Rate when
	// InPlayRate is set. GetFrameDelta returns Delta Time, or Get Scaled Delta Time when bInReadScaledDeltaTime is set.
	// Reads the curve, and the System's Delta Time as written after Run Anim Node.
	// The curve's constant is a 0.25 sentinel, so a binding that never calls the System fails the curve check.
	// The variable starts at -1, so a write after Run Anim Node that never ran fails the delta check.
	FString RunAnimTreeWithSystemFunctionBinding(TOptional<float> InPlayRate, FSystemFunctionBindingResult& OutResult,
		bool bInReadScaledDeltaTime = false)
	{
		using namespace UE::UAF::Tests::AnimNodeEval;

		USkeletalMesh* SkeletalMesh = LoadTestSkeletalMesh();
		UAnimSequence* Sequence = SkeletalMesh != nullptr ? MakeTestSequence(SkeletalMesh->GetSkeleton()) : nullptr;
		if (Sequence == nullptr)
		{
			return TEXT("Test mesh or sequence creation failed");
		}

		const FName TestCurveName(TEXT("TestCurve"));
		const FName ObservedDeltaName(TEXT("ObservedDelta"));
		TStrongObjectPtr<UE::UAF::UUAFAnimTree> AnimTree;
		bool bAddedDeltaTimeFunction = false;

		UUAFSystem* System = nullptr;
		FString Error = BuildAnimNodeTestSystem(
			[&](UUAFSystem* InSystem) -> TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>
			{
				UAFTestsUtilities::AddVariable(InSystem, FAnimNextParamType::GetType<float>(), ObservedDeltaName.ToString(), TEXT("-1.0"));
				bAddedDeltaTimeFunction = bInReadScaledDeltaTime
					? UAFTestsUtilities::AddUnitOutputFunction(InSystem, TEXT("GetFrameDelta"), FRigUnit_UAFGetScaledDeltaTime::StaticStruct(),
						GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_UAFGetScaledDeltaTime, ScaledDeltaTime))
					: UAFTestsUtilities::AddDeltaTimeFunction(InSystem);

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> TreeRoot = MakeModifyCurveDesc(
					UE::UAF::EUAFModifyCurveApplyMode::Overwrite, TestCurveName, /*sentinel constant*/0.25f, /*Alpha=*/1.0f,
					MakeSequencePlayerDesc(Sequence));
				TreeRoot.GetMutable<UE::UAF::FUAFModifyCurveNodeDesc>().ModifyCurveParameters[0].CurveValue.SetBinding(
					UAFTestsUtilities::MakeSystemFunctionBinding(InSystem, TEXT("GetFrameDelta")));
				if (InPlayRate.IsSet())
				{
					TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> ScalePlayRate;
					UE::UAF::FUAFScalePlayRateNodeDesc& ScalePlayRateDesc = ScalePlayRate.InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
					ScalePlayRateDesc.PlayRateMultiplier.SetConstantValue(InPlayRate.GetValue());
					ScalePlayRateDesc.Input = MoveTemp(TreeRoot);
					TreeRoot = MoveTemp(ScalePlayRate);
				}
				AnimTree.Reset(CreateCompiledAnimTree(TreeRoot));

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Tree;
				Tree.InitializeAs<UE::UAF::FUAFAnimTreeNodeDesc>();
				Tree.GetMutable<UE::UAF::FUAFAnimTreeNodeDesc>().AnimTree = AnimTree.Get();
				return Tree;
			},
			System);
		if (!Error.IsEmpty())
		{
			return Error;
		}
		if (!bAddedDeltaTimeFunction || AnimTree.Get() == nullptr || !AddDeltaTimeWriteAfterRunAnimNode(System, ObservedDeltaName))
		{
			return TEXT("Building the delta time function, the anim tree or the delta time write failed");
		}

		return RunSystem(System, SkeletalMesh, /*NumFrames=*/ 3, [&](const UE::UAF::FSystemReference& InSystemRef)
		{
			InSystemRef.ReadComponent<FUAFSystemOutputComponent>([&](TConstStructView<FUAFSystemOutputComponent> InView)
			{
				OutResult.CurveValue = InView.Get().GetCurrentPose().Curves.Get(TestCurveName, OutResult.bCurveFound);
			});
			OutResult.ReadResult = InSystemRef.DebugReadInternalVariable(FAnimNextVariableReference::FromName(ObservedDeltaName, System),
				FAnimNextParamType::GetType<float>(), [&OutResult](TConstArrayView<uint8> InData)
				{
					if (InData.Num() == sizeof(float))
					{
						FMemory::Memcpy(&OutResult.ObservedDelta, InData.GetData(), sizeof(float));
					}
				});
		});
	}

	// An anim tree's instance has no frame delta of its own. A System function bound inside it must see the System's delta,
	// and must not zero the System's Delta Time for the nodes after Run Anim Node.
	TEST_METHOD(AnimTree_SystemFunctionBinding_KeepsSystemDeltaTimeAfterRunAnimNode)
	{
		FSystemFunctionBindingResult Result;
		ASSERT_THAT(AreEqual(FString(), RunAnimTreeWithSystemFunctionBinding({}, Result)));

		ASSERT_THAT(IsTrue(Result.bCurveFound));
		ASSERT_THAT(IsNear(0.1f, Result.CurveValue, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsTrue(Result.ReadResult == EPropertyBagResult::Success));
		ASSERT_THAT(IsNear(0.1f, Result.ObservedDelta, UE_KINDA_SMALL_NUMBER));
	}

	// Under a play rate the bound function still runs on the System's Delta Time, which is unchanged after the update
	TEST_METHOD(AnimTree_SystemFunctionBindingUnderAPlayRate_SeesTheSystemDeltaTime)
	{
		FSystemFunctionBindingResult Result;
		ASSERT_THAT(AreEqual(FString(), RunAnimTreeWithSystemFunctionBinding(2.0f, Result)));

		ASSERT_THAT(IsTrue(Result.bCurveFound));
		ASSERT_THAT(IsNear(0.1f, Result.CurveValue, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsTrue(Result.ReadResult == EPropertyBagResult::Success));
		ASSERT_THAT(IsNear(0.1f, Result.ObservedDelta, UE_KINDA_SMALL_NUMBER));
	}

	// A bound function reads the node's play-rate-scaled delta through Get Scaled Delta Time
	TEST_METHOD(AnimTree_SystemFunctionBindingUnderAPlayRate_GetScaledDeltaTimeSeesThePlayRate)
	{
		FSystemFunctionBindingResult Result;
		ASSERT_THAT(AreEqual(FString(), RunAnimTreeWithSystemFunctionBinding(2.0f, Result, /*bInReadScaledDeltaTime*/ true)));

		ASSERT_THAT(IsTrue(Result.bCurveFound));
		ASSERT_THAT(IsNear(0.2f, Result.CurveValue, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsTrue(Result.ReadResult == EPropertyBagResult::Success));
		ASSERT_THAT(IsNear(0.1f, Result.ObservedDelta, UE_KINDA_SMALL_NUMBER));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
