// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for UAF State Trees (plan rows G3-0xx).
// State trees are authored in C++ (UAnimNextStateTreeFactory + UStateTreeEditorData builder API), compiled, and run
// through a transient System (FUAFStateTreeNodeDesc -> Run Anim Node -> Write System Output). Active-state evidence
// comes from UAF Set Variable tasks writing shared variables, and from a marker curve each state's clip carries.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"
#include "UAFScopedContentFolder.h"

#include "CQTest.h"
#include "UAFStateTreeChooserHarness.h"

#include "AnimNextStateTree.h"
#include "AnimNextStateTreeFactory.h"
#include "AnimNextStateTreeSchema.h"
#include "AnimNode/UAFStateTreeNode.h"
#include "AnimNode/UAFConditions/UAFAngleThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFBoolCompareCondition.h"
#include "AnimNode/UAFConditions/UAFDistanceThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFEnumCompareCondition.h"
#include "AnimNode/UAFConditions/UAFFloatCompareCondition.h"
#include "AnimNode/UAFConditions/UAFIntegerCompareCondition.h"
#include "AnimNode/UAFConditions/UAFNameCompareCondition.h"
#include "AnimNode/UAFConditions/UAFObjectIsValidCondition.h"
#include "AnimNode/UAFConditions/UAFQuatThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFTransformThresholdCondition.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "ObjectTools.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeNodeBase.h"
#include "StateTreeState.h"
#include "Tasks/UAFAnimationTask.h"
#include "Tasks/UAFStateTreeSetVariableTask.h"
#include "AnimNode/UAFConditions/UAFInBranchWindowCondition.h"
#include "AnimNode/UAFConditions/UAFTimeActiveCondition.h"
#include "AnimNode/UAFConditions/UAFTimeRemainingCondition.h"
#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "Considerations/StateTreeCommonConsiderations.h"
#include "Editor.h"
#include "GameplayTagsManager.h"
#include "Notifies/UAFBranchWindowNotifyState.h"
#include "ScopedTransaction.h"
#include "UAFStateTreeTestTypes.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "UObject/SavePackage.h"

namespace UE::UAF::Coverage::StateTree
{
	using namespace UE::UAF::Coverage::StateTreeChooserHarness;

	// ICompileNodeContext stand-in that records validation errors (port of the LLT FTestCompileContext).
	class FCoverageCompileContext final : public UE::StateTree::ICompileNodeContext
	{
	public:
		virtual void AddValidationError(const FText& Message) override { Errors.Add(Message); }
		virtual FStateTreeDataView GetInstanceDataView() const override { return {}; }
		virtual bool HasBindingForProperty(const FName /*PropertyName*/) const override { return false; }

		TArray<FText> Errors;
	};

	inline FUAFPropertyBinding MakeVariableBinding(const UObject* InOwner, FName InVariable)
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariable, InOwner);
		return Binding;
	}

	// Every FBindableValueBase member tagged meta=(RequireBinding) on a condition struct.
	inline TArray<const FStructProperty*> GetRequireBindingProperties(const UScriptStruct* InStruct)
	{
		TArray<const FStructProperty*> Result;
		for (TFieldIterator<FStructProperty> It(InStruct); It; ++It)
		{
			if (It->Struct && It->Struct->IsChildOf(FBindableValueBase::StaticStruct()) && It->HasMetaData(TEXT("RequireBinding")))
			{
				Result.Add(*It);
			}
		}
		return Result;
	}

	// A factory-created UAF State Tree with its editor data and root state.
	struct FCoverageStateTree
	{
		UAnimNextStateTree* Asset = nullptr;
		UStateTreeEditorData* EditorData = nullptr;
		UStateTreeState* Root = nullptr;

		bool IsValid() const { return Asset && EditorData && Root; }
	};

	inline FCoverageStateTree CreateStateTree(UUAFSharedVariables* InSV, const TCHAR* InName = TEXT(""))
	{
		FCoverageStateTree Result;
		Result.Asset = Cast<UAnimNextStateTree>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UAnimNextStateTreeFactory>(GetTransientPackage()), UAnimNextStateTree::StaticClass(), InName));
		if (Result.Asset == nullptr || Result.Asset->StateTree == nullptr)
		{
			return Result;
		}
		if (InSV != nullptr && UAFTestsUtilities::AddSharedVariables(Result.Asset, InSV) == nullptr)
		{
			return Result;
		}
		Result.EditorData = Cast<UStateTreeEditorData>(Result.Asset->StateTree->EditorData);
		if (Result.EditorData && Result.EditorData->SubTrees.Num() > 0)
		{
			Result.Root = Result.EditorData->SubTrees[0];
		}
		return Result;
	}

	// Nodes are created through their UScriptStruct so MinimalAPI node types never need their vtables linked here.
	inline FStateTreeEditorNode& AddEditorNode(TArray<FStateTreeEditorNode>& InNodes, UObject* InOuter, const UScriptStruct* InStruct)
	{
		FStateTreeEditorNode& Node = InNodes.AddDefaulted_GetRef();
		Node.InitializeAs(InOuter, InStruct);
		return Node;
	}

	// UAF Set Variable task writing InValue to InSV.InVariable at InFrequency.
	inline FStateTreeEditorNode& AddSetFloatTask(UStateTreeState& InState, const UUAFSharedVariables* InSV, FName InVariable, float InValue,
		EStateTreeFunctionCallFrequency InFrequency = EStateTreeFunctionCallFrequency::OnEnter)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InState.Tasks, &InState, FUAFStateTreeSetVariableTask::StaticStruct());
		Node.Node.GetMutable<FUAFStateTreeSetVariableTask>().CallFunctionFrequency = InFrequency;
		FUAFStateTreeSetVariableTaskInstanceData& Data = Node.Instance.GetMutable<FUAFStateTreeSetVariableTaskInstanceData>();
		Data.Variable = FAnimNextVariableReference::FromName(InVariable, InSV);
		Data.Value.AddProperty(InVariable, EPropertyBagPropertyType::Float);
		Data.Value.SetValueFloat(InVariable, InValue);
		return Node;
	}

	// UAF Animation task playing InSequence, entered with InBlend.
	inline FStateTreeEditorNode& AddAnimationTask(UStateTreeState& InState, UAnimSequence* InSequence, float InBlendTime,
		UE::UAF::EAnimAssetLoopMode InLoopMode = UE::UAF::EAnimAssetLoopMode::ForceLoop)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InState.Tasks, &InState, FUAFAnimationTask::StaticStruct());
		FUAFAnimationTask& Task = Node.Node.GetMutable<FUAFAnimationTask>();
		Task.AnimNode.SetBase(MakeSequencePlayerDesc(InSequence, InLoopMode));
		Task.DefaultTransitionBlend = MakeLinearTransition(InBlendTime);
		return Node;
	}

	// UAF Float Compare (Value bound to InSV.InVariable) appended to InNodes. InSV is whichever asset owns the variable.
	inline FStateTreeEditorNode& AddFloatCompare(TArray<FStateTreeEditorNode>& InNodes, UStateTreeState& InOuter, const UObject* InSV,
		FName InVariable, UE::StateTree::EComparisonOperator InOperator, double InCompareValue)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InNodes, &InOuter, UE::UAF::StateTree::FUAFFloatCompareCondition::StaticStruct());
		UE::UAF::StateTree::FUAFFloatCompareCondition& Cond = Node.Node.GetMutable<UE::UAF::StateTree::FUAFFloatCompareCondition>();
		Cond.Value.SetBinding(MakeVariableBinding(InSV, InVariable));
		Cond.Operator = InOperator;
		Cond.CompareValue.SetConstantValue(InCompareValue);
		Cond.Tolerance = 0.0;
		return Node;
	}

	inline FStateTreeTransition& AddTransition(UStateTreeState& InFrom, EStateTreeTransitionTrigger InTrigger, const UStateTreeState* InTo,
		EStateTreeTransitionPriority InPriority = EStateTreeTransitionPriority::Normal)
	{
		FStateTreeTransition& Transition = InFrom.AddTransition(InTrigger, EStateTreeTransitionType::GotoState, InTo);
		Transition.Priority = InPriority;
		return Transition;
	}

	inline TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeStateTreeDesc(UAnimNextStateTree* InStateTree)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::StateTree::FUAFStateTreeNodeDesc>();
		Desc.GetMutable<UE::UAF::StateTree::FUAFStateTreeNodeDesc>().SetStateTree(InStateTree);
		return Desc;
	}

	// Recompiles the UAF State Tree asset (RigVM + inner State Tree), returns whether the inner tree is ready to run.
	inline bool CompileStateTree(const FCoverageStateTree& InTree)
	{
		UUAFRigVMAssetLibrary::RecompileVM(InTree.Asset);
		return InTree.Asset->StateTree && InTree.Asset->StateTree->IsReadyToRun();
	}

	// Compiles the inner State Tree directly and returns the compiler log text.
	inline bool CompileInnerStateTree(const FCoverageStateTree& InTree, FString& OutLog)
	{
		FStateTreeCompilerLog Log;
		const bool bResult = UStateTreeEditingSubsystem::CompileStateTree(InTree.Asset->StateTree, Log);
		OutLog.Reset();
		for (const TSharedRef<FTokenizedMessage>& Message : Log.ToTokenizedMessages())
		{
			OutLog += Message->ToText().ToString();
			OutLog += TEXT("\n");
		}
		return bResult;
	}
	inline FStateTreeEditorNode& AddTimeRemaining(TArray<FStateTreeEditorNode>& InNodes, UStateTreeState& InOuter,
		UE::StateTree::EComparisonOperator InOperator, double InSeconds)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InNodes, &InOuter, UE::UAF::StateTree::FUAFTimeRemainingCondition::StaticStruct());
		UE::UAF::StateTree::FUAFTimeRemainingCondition& Cond = Node.Node.GetMutable<UE::UAF::StateTree::FUAFTimeRemainingCondition>();
		Cond.Operator = InOperator;
		Cond.CompareValue.SetConstantValue(InSeconds);
		Cond.Tolerance = 0.0;
		// Coverage measures the raw clip time; subtracting the transition's blend time is covered by the payload tests
		Cond.bEarlyOutForBlending = false;
		return Node;
	}

	inline FStateTreeEditorNode& AddTimeActive(TArray<FStateTreeEditorNode>& InNodes, UStateTreeState& InOuter,
		UE::StateTree::EComparisonOperator InOperator, double InSeconds)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InNodes, &InOuter, UE::UAF::StateTree::FUAFTimeActiveCondition::StaticStruct());
		UE::UAF::StateTree::FUAFTimeActiveCondition& Cond = Node.Node.GetMutable<UE::UAF::StateTree::FUAFTimeActiveCondition>();
		Cond.Operator = InOperator;
		Cond.CompareValue.SetConstantValue(InSeconds);
		Cond.Tolerance = 0.0;
		return Node;
	}

	inline FStateTreeEditorNode& AddInBranchWindow(TArray<FStateTreeEditorNode>& InNodes, UStateTreeState& InOuter, const FGameplayTag& InTag)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InNodes, &InOuter, UE::UAF::StateTree::FUAFInBranchWindowCondition::StaticStruct());
		Node.Node.GetMutable<UE::UAF::StateTree::FUAFInBranchWindowCondition>().WindowTag = InTag;
		return Node;
	}

	inline FStateTreeEditorNode& AddGaitEquals(TArray<FStateTreeEditorNode>& InNodes, UStateTreeState& InOuter, const UUAFSharedVariables* InSV,
		FName InVariable, EUAFGait InGait)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InNodes, &InOuter, UE::UAF::StateTree::FUAFEnumCompareCondition::StaticStruct());
		UE::UAF::StateTree::FUAFEnumCompareCondition& Cond = Node.Node.GetMutable<UE::UAF::StateTree::FUAFEnumCompareCondition>();
		Cond.Value.SetBinding(MakeVariableBinding(InSV, InVariable));
		Cond.Operator = UE::UAF::StateTree::EUAFEqualityOperator::Equal;
		Cond.CompareValue = FBindableEnum(InGait);
		return Node;
	}

	// UAF Set Variable task writing an enum value.
	inline FStateTreeEditorNode& AddSetGaitTask(UStateTreeState& InState, const UUAFSharedVariables* InSV, FName InVariable, EUAFGait InValue)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InState.Tasks, &InState, FUAFStateTreeSetVariableTask::StaticStruct());
		Node.Node.GetMutable<FUAFStateTreeSetVariableTask>().CallFunctionFrequency = EStateTreeFunctionCallFrequency::OnEnter;
		FUAFStateTreeSetVariableTaskInstanceData& Data = Node.Instance.GetMutable<FUAFStateTreeSetVariableTaskInstanceData>();
		Data.Variable = FAnimNextVariableReference::FromName(InVariable, InSV);
		Data.Value.AddProperty(InVariable, EPropertyBagPropertyType::Enum, StaticEnum<EUAFGait>());
		Data.Value.SetValueEnum(InVariable, InValue);
		return Node;
	}

	// UAF Animation task playing an arbitrary anim node desc.
	inline FStateTreeEditorNode& AddAnimNodeTask(UStateTreeState& InState, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc, float InBlendTime)
	{
		FStateTreeEditorNode& Node = AddEditorNode(InState.Tasks, &InState, FUAFAnimationTask::StaticStruct());
		FUAFAnimationTask& Task = Node.Node.GetMutable<FUAFAnimationTask>();
		Task.AnimNode.SetBase(InDesc);
		Task.DefaultTransitionBlend = MakeLinearTransition(InBlendTime);
		return Node;
	}

	inline FGameplayTag CovTag(const TCHAR* InName)
	{
		return UGameplayTagsManager::Get().AddNativeGameplayTag(FName(InName));
	}

	// Adds a UAF Branch Window notify state spanning [InStart, InStart + InDuration] to InSequence.
	inline void AddBranchWindow(UAnimSequence* InSequence, const FGameplayTag& InTag, float InStart, float InDuration)
	{
		UUAFBranchWindowNotifyState* Window = NewObject<UUAFBranchWindowNotifyState>(InSequence);
		Window->WindowTag = InTag;
		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("CovBranchWindow");
		NotifyEvent.NotifyStateClass = Window;
		NotifyEvent.SetTime(InStart);
		NotifyEvent.SetDuration(InDuration);
		NotifyEvent.TrackIndex = 0;
		const int32 NotifyIndex = InSequence->Notifies.Add(NotifyEvent);
		if (InSequence->AnimNotifyTracks.Num() == 0)
		{
			FAnimNotifyTrack Track;
			Track.TrackName = TEXT("CovTrack");
			Track.TrackColor = FLinearColor::White;
			InSequence->AnimNotifyTracks.Add(MoveTemp(Track));
		}
		InSequence->AnimNotifyTracks[0].Notifies.Add(&InSequence->Notifies[NotifyIndex]);
	}

	inline int32 CountStateNodes(const UStateTree* InStateTree)
	{
		return InStateTree ? InStateTree->GetStates().Num() : 0;
	}


TEST_CLASS(FUAFStateTreeTests, "Animation.UAF.Coverage.StateTree")
{
	TArray<TWeakObjectPtr<UObject>> CreatedAssets;

	AFTER_EACH()
	{
		// A failed assert skips a latent test's remaining steps, so a play session it started is ended here.
		// EndPlayMap does not check for a session itself; it also clears a queued end request.
		if (GEditor)
		{
			if (GEditor->PlayWorld)
			{
				GEditor->EndPlayMap();
			}
			else if (GEditor->IsPlaySessionInProgress())
			{
				GEditor->CancelRequestPlaySession();
			}
		}
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		// Reverse creation order, so importers go before the Shared Variables they import
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Object = CreatedAssets[Index].Get())
			{
				ObjectTools::DeleteSingleObject(Object, /*bPerformReferenceCheck*/ false);
			}
		}
		CreatedAssets.Reset();
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	template<typename T>
	T* Track(T* InObject)
	{
		if (InObject)
		{
			CreatedAssets.Add(InObject);
		}
		return InObject;
	}

	// Shared Variables asset holding float variables (default 0), compiled.
	UUAFSharedVariables* MakeFloatSV(const TCHAR* InName, std::initializer_list<const TCHAR*> InFloatVars)
	{
		using namespace UE::UAF::Coverage::StateTree;
		UUAFSharedVariables* SV = Track(CreateSharedVariables(InName));
		if (SV == nullptr)
		{
			return nullptr;
		}
		for (const TCHAR* Var : InFloatVars)
		{
			if (!AddVar(SV, Var, FAnimNextParamType::GetType<float>(), TEXT("0.0")))
			{
				return nullptr;
			}
		}
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		return SV;
	}

	// Compiles InTree, wraps it in a System importing InSV and starts it. Returns an error description, empty on success.
	FString Launch(const UE::UAF::Coverage::StateTree::FCoverageStateTree& InTree, UUAFSharedVariables* InSV, USkeletalMesh* InMesh,
		TUniquePtr<UE::UAF::Coverage::StateTreeChooserHarness::FCoverageRunner>& OutRunner)
	{
		using namespace UE::UAF::Coverage::StateTree;
		if (!CompileStateTree(InTree))
		{
			return TEXT("State Tree failed to compile");
		}
		UUAFSystem* System = nullptr;
		const FString Error = BuildSystem(MakeStateTreeDesc(InTree.Asset), InSV, System);
		if (!Error.IsEmpty())
		{
			return Error;
		}
		Track(System);
		OutRunner = MakeUnique<FCoverageRunner>(System, InMesh);
		return OutRunner->Error;
	}

	static constexpr float Dt = UE::UAF::Coverage::DefaultTickDelta;


	// CovID: G3-005 - Unbound required condition binding blocks State Tree compile (port of the 10 WITH_EDITOR
	// ::CompileRequiresBinding LLTs, which the WITH_EDITOR=0 UAFAll LLT target never compiles)
	TEST_METHOD(CompileRequiresBinding_AllUAFConditions)
	{
		// The conditions are bound to a variable that does not exist, so each compile reports it
		TestRunner->AddExpectedMessagePlain(TEXT("Unable to retrieve Variable Guid"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		using namespace UE::UAF::StateTree;
		using namespace UE::UAF::Coverage::StateTree;

		const UScriptStruct* Conditions[] =
		{
			FUAFFloatCompareCondition::StaticStruct(),
			FUAFIntegerCompareCondition::StaticStruct(),
			FUAFEnumCompareCondition::StaticStruct(),
			FUAFNameCompareCondition::StaticStruct(),
			FUAFBoolCompareCondition::StaticStruct(),
			FUAFDistanceThresholdCondition::StaticStruct(),
			FUAFQuatThresholdCondition::StaticStruct(),
			FUAFTransformThresholdCondition::StaticStruct(),
			FUAFAngleThresholdCondition::StaticStruct(),
			FUAFObjectIsValidCondition::StaticStruct(),
		};

		for (const UScriptStruct* ConditionStruct : Conditions)
		{
			const FString Name = ConditionStruct->GetName();
			const TArray<const FStructProperty*> Required = GetRequireBindingProperties(ConditionStruct);
			ASSERT_THAT(IsTrue(Required.Num() > 0, *FString::Printf(TEXT("%s has a RequireBinding property"), *Name)));

			// Unbound -> Invalid with one error per required property, naming the property
			FInstancedStruct Unbound;
			Unbound.InitializeAs(ConditionStruct);
			FCoverageCompileContext UnboundContext;
			const EDataValidationResult UnboundResult = Unbound.GetMutable<FStateTreeNodeBase>().Compile(UnboundContext);
			ASSERT_THAT(IsTrue(UnboundResult == EDataValidationResult::Invalid, *FString::Printf(TEXT("%s unbound is Invalid"), *Name)));
			ASSERT_THAT(AreEqual(Required.Num(), UnboundContext.Errors.Num(), *FString::Printf(TEXT("%s error count"), *Name)));
			ASSERT_THAT(IsTrue(UnboundContext.Errors[0].ToString().Contains(TEXT("requires a variable or function binding")),
				*FString::Printf(TEXT("%s message: %s"), *Name, *UnboundContext.Errors[0].ToString())));

			// Bound -> Valid, no errors
			FInstancedStruct Bound;
			Bound.InitializeAs(ConditionStruct);
			for (const FStructProperty* Property : Required)
			{
				Property->ContainerPtrToValuePtr<FBindableValueBase>(Bound.GetMutableMemory())->SetBinding(MakeVariableBinding(GetTransientPackage(), TEXT("Any")));
			}
			FCoverageCompileContext BoundContext;
			const EDataValidationResult BoundResult = Bound.GetMutable<FStateTreeNodeBase>().Compile(BoundContext);
			ASSERT_THAT(IsTrue(BoundResult == EDataValidationResult::Valid, *FString::Printf(TEXT("%s bound is Valid"), *Name)));
			ASSERT_THAT(AreEqual(0, BoundContext.Errors.Num(), *FString::Printf(TEXT("%s bound has no errors"), *Name)));
		}

		// End to end: an unbound enter condition fails the real State Tree compile and leaves the tree not runnable
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovST_RequireBinding")));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Speed"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		FCoverageStateTree Tree = CreateStateTree(SV, TEXT("ST_CovRequireBinding"));
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& Child = Tree.Root->AddChildState(TEXT("Gated"));
		FStateTreeEditorNode& CondNode = AddEditorNode(Child.EnterConditions, &Child, FUAFFloatCompareCondition::StaticStruct());

		TestRunner->AddExpectedError(TEXT("requires a variable or function binding"), EAutomationExpectedErrorFlags::Contains, -1);
		TestRunner->AddExpectedError(TEXT("Failed to compile 'StateTree"), EAutomationExpectedErrorFlags::Contains, -1);
		TestRunner->AddExpectedError(TEXT("Failed to create state enter condition"), EAutomationExpectedErrorFlags::Contains, -1);
		FString Log;
		ASSERT_THAT(IsFalse(CompileInnerStateTree(Tree, Log), TEXT("Unbound required binding fails the compile")));
		ASSERT_THAT(IsTrue(Log.Contains(TEXT("requires a variable or function binding")), *Log));
		ASSERT_THAT(IsFalse(Tree.Asset->StateTree->IsReadyToRun(), TEXT("A failed compile leaves nothing runnable")));

		CondNode.Node.GetMutable<FUAFFloatCompareCondition>().Value.SetBinding(MakeVariableBinding(SV, TEXT("Speed")));
		ASSERT_THAT(IsTrue(CompileInnerStateTree(Tree, Log), *Log));
		ASSERT_THAT(IsTrue(Tree.Asset->StateTree->IsReadyToRun()));
	}

	// CovID: G3-016 - On Tick transition checked every frame, fires on the first frame the condition is true
	TEST_METHOD(OnTickTransition_FiresOnFirstTrueFrame)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* MoveSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 2.0f, true);

		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovST_OnTick")));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("InputAmount"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("StateId"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		FCoverageStateTree Tree = CreateStateTree(SV, TEXT("ST_CovOnTick"));
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
		UStateTreeState& Moving = Tree.Root->AddChildState(TEXT("Moving"));
		AddAnimationTask(Idle, IdleSeq, 0.0f);
		AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
		AddAnimationTask(Moving, MoveSeq, 0.0f);
		AddSetFloatTask(Moving, SV, TEXT("StateId"), 2.0f);
		FStateTreeTransition& ToMoving = AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Moving);
		AddFloatCompare(ToMoving.Conditions, Idle, SV, TEXT("InputAmount"), UE::StateTree::EComparisonOperator::Greater, 0.25);
		ASSERT_THAT(IsTrue(CompileStateTree(Tree)));

		UUAFSystem* System = nullptr;
		ASSERT_THAT(AreEqual(FString(), BuildSystem(MakeStateTreeDesc(Tree.Asset), SV, System)));
		Track(System);

		FCoverageRunner Runner(System, Mesh);
		ASSERT_THAT(IsTrue(Runner.IsValid(), Runner.Error));
		Runner.Watch<float>(SV, TEXT("StateId"));

		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			Runner.Tick(UE::UAF::Coverage::DefaultTickDelta);
			ASSERT_THAT(IsNear(1.0f, Runner.GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Idle while InputAmount <= 0.25")));
		}
		ASSERT_THAT(IsNear(1.0f, Runner.ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Idle clip on the output pose")));

		// Exactly at the threshold the strict Greater still fails
		Runner.Set<float>(SV, TEXT("InputAmount"), 0.25f);
		Runner.Tick(UE::UAF::Coverage::DefaultTickDelta);
		ASSERT_THAT(IsNear(1.0f, Runner.GetFloat(TEXT("StateId")), 1.e-4f));

		Runner.Set<float>(SV, TEXT("InputAmount"), 0.5f);
		Runner.Tick(UE::UAF::Coverage::DefaultTickDelta);
		ASSERT_THAT(IsNear(2.0f, Runner.GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Moving entered on the first frame the condition is true")));
		Runner.Tick(UE::UAF::Coverage::DefaultTickDelta);
		ASSERT_THAT(IsNear(2.0f, Runner.ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Moving clip on the output pose")));
	}

	// CovID: G3-009 - Time Remaining <= 0.3 without a Time Active > 0 guard vs with the guard
	TEST_METHOD(TimeRemaining_EntryFrame_GuardedByTimeActive)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* StartSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 2.0f, false);
		UAnimSequence* LoopSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 3.0f, true);

		// Returns the number of frames spent in Start (StateId == 2 after the tick), -1 on setup failure, -2 if Loop was never reached
		auto RunVariant = [&](bool bGuard, float InStartBlend) -> int32
		{
			UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_TimeRemaining"), { TEXT("Go"), TEXT("StateId") });
			FCoverageStateTree Tree = CreateStateTree(SV);
			Track(Tree.Asset);
			if (SV == nullptr || !Tree.IsValid())
			{
				return -1;
			}
			UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
			UStateTreeState& Start = Tree.Root->AddChildState(TEXT("Start"));
			UStateTreeState& Loop = Tree.Root->AddChildState(TEXT("Loop"));
			AddAnimationTask(Idle, IdleSeq, 0.0f);
			AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
			AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Start).Conditions, Idle, SV, TEXT("Go"), UE::StateTree::EComparisonOperator::Greater, 0.5);
			AddAnimationTask(Start, StartSeq, InStartBlend, UE::UAF::EAnimAssetLoopMode::Auto);
			AddSetFloatTask(Start, SV, TEXT("StateId"), 2.0f);
			FStateTreeTransition& ToLoop = AddTransition(Start, EStateTreeTransitionTrigger::OnTick, &Loop);
			AddTimeRemaining(ToLoop.Conditions, Start, UE::StateTree::EComparisonOperator::LessOrEqual, 0.3);
			if (bGuard)
			{
				AddTimeActive(ToLoop.Conditions, Start, UE::StateTree::EComparisonOperator::Greater, 0.0);
			}
			AddAnimationTask(Loop, LoopSeq, 0.0f);
			AddSetFloatTask(Loop, SV, TEXT("StateId"), 3.0f);

			TUniquePtr<FCoverageRunner> Runner;
			if (!Launch(Tree, SV, Mesh, Runner).IsEmpty())
			{
				return -1;
			}
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 3);
			Runner->Set<float>(SV, TEXT("Go"), 1.0f);
			int32 FramesInStart = 0;
			for (int32 Frame = 0; Frame < 45; ++Frame)
			{
				Runner->Tick(Dt);
				FramesInStart += FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 2.0f) ? 1 : 0;
			}
			return FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 3.0f) ? FramesInStart : -2;
		};

		const int32 Unguarded = RunVariant(false, 0.0f);
		const int32 UnguardedBlend = RunVariant(false, 0.2f);
		const int32 Guarded = RunVariant(true, 0.0f);
		const FString Summary = FString::Printf(TEXT("frames in Start: unguarded=%d unguarded+0.2s blend=%d guarded=%d"), Unguarded, UnguardedBlend, Guarded);
		ASSERT_THAT(IsTrue(Unguarded >= 0 && UnguardedBlend >= 0 && Guarded >= 0, *(TEXT("Setup / Loop reached: ") + Summary)));
		// Guarded: Start plays until ~0.3 s remain on the 1 s clip (0.7 s at 30 Hz = 21 frames)
		ASSERT_THAT(IsTrue(Guarded >= 19 && Guarded <= 23, *Summary));
		// Docs mismatch (DOC-393/DOC-109/DOC-115): without the Time Active guard the transition does NOT fire on the entry
		// frame. FUAFStateTreeNodeContext::QueryPlaybackInfo reads the newly started clip's timeline, whose Time Remaining is
		// the full clip length on entry, so Start plays the same ~0.7 s with or without the guard (also with an entry blend).
		ASSERT_THAT(IsTrue(Unguarded >= 19 && Unguarded <= 23, *(TEXT("Unguarded Start is not skipped: ") + Summary)));
		ASSERT_THAT(IsTrue(UnguardedBlend >= 19 && UnguardedBlend <= 23, *(TEXT("Unguarded Start with an entry blend is not skipped: ") + Summary)));
	}

	// CovID: G3-007 - Time Active above the clip length never fires on a looping clip; a transition Delay does
	TEST_METHOD(TimeActiveAboveClipLength_NeverFires_DelayFires)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);

		// Returns the frame Break was entered at, INDEX_NONE if never, -2 on setup failure or a missed read
		auto RunVariant = [&](bool bDelay) -> int32
		{
			UUAFSharedVariables* SV = MakeFloatSV(bDelay ? TEXT("SV_CovST_TADelay") : TEXT("SV_CovST_TAOver"), { TEXT("StateId") });
			FCoverageStateTree Tree = CreateStateTree(SV);
			Track(Tree.Asset);
			if (SV == nullptr || !Tree.IsValid())
			{
				return -2;
			}
			UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("IdleLoop"));
			UStateTreeState& Break = Tree.Root->AddChildState(TEXT("IdleBreak"));
			AddAnimationTask(Idle, IdleSeq, 0.0f);
			AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
			FStateTreeTransition& ToBreak = AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Break);
			if (bDelay)
			{
				ToBreak.bDelayTransition = true;
				ToBreak.DelayDuration = 1.2f;
				ToBreak.DelayRandomVariance = 0.0f;
			}
			else
			{
				AddTimeActive(ToBreak.Conditions, Idle, UE::StateTree::EComparisonOperator::Greater, 1.2);
			}
			AddSetFloatTask(Break, SV, TEXT("StateId"), 2.0f);

			TUniquePtr<FCoverageRunner> Runner;
			if (!Launch(Tree, SV, Mesh, Runner).IsEmpty())
			{
				return -2;
			}
			Runner->Watch<float>(SV, TEXT("StateId"));
			for (int32 Frame = 1; Frame <= 90; ++Frame)
			{
				Runner->Tick(Dt);
				if (FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 2.0f))
				{
					return Frame;
				}
			}
			// "Never entered" only counts if every frame was actually read
			return Runner->MissedWatches().IsEmpty() ? INDEX_NONE : -2;
		};

		const int32 TimeActiveFrame = RunVariant(false);
		ASSERT_THAT(AreEqual(INDEX_NONE, TimeActiveFrame, TEXT("Time Active > 1.2 on a 1 s looping clip never fires in 3 s")));
		const int32 DelayFrame = RunVariant(true);
		ASSERT_THAT(IsTrue(DelayFrame >= 35 && DelayFrame <= 39, *FString::Printf(TEXT("Delay 1.2 s fires at ~frame 36 (got %d)"), DelayFrame)));
	}

	// CovID: G3-013 - A failing enter condition moves selection to the next sibling; all failing keeps the previous state
	TEST_METHOD(EnterConditions_FallThroughToSibling)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* WalkSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 10.0f, true);
		UAnimSequence* RunSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 11.0f, true);

		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovST_EnterCond")));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Input"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("StateId"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Gait"), GaitType(), TEXT("Walk"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
		UStateTreeState& Loop = Tree.Root->AddChildState(TEXT("Loop"));
		UStateTreeState& LoopWalk = Loop.AddChildState(TEXT("LoopWalk"));
		UStateTreeState& LoopRun = Loop.AddChildState(TEXT("LoopRun"));
		AddAnimationTask(Idle, IdleSeq, 0.0f);
		AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
		AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Loop).Conditions, Idle, SV, TEXT("Input"), UE::StateTree::EComparisonOperator::Greater, 0.1);
		AddGaitEquals(LoopWalk.EnterConditions, LoopWalk, SV, TEXT("Gait"), EUAFGait::Walk);
		AddAnimationTask(LoopWalk, WalkSeq, 0.0f);
		AddSetFloatTask(LoopWalk, SV, TEXT("StateId"), 10.0f);
		AddGaitEquals(LoopRun.EnterConditions, LoopRun, SV, TEXT("Gait"), EUAFGait::Run);
		AddAnimationTask(LoopRun, RunSeq, 0.0f);
		AddSetFloatTask(LoopRun, SV, TEXT("StateId"), 11.0f);

		// Gait = Sprint: no Loop child passes, the Idle -> Loop selection fails and Idle stays active (no null pose)
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->SetRaw(SV, TEXT("Gait"), GaitType(), { static_cast<uint8>(EUAFGait::Sprint) });
			Runner->Tick(Dt, 2);
			Runner->Set<float>(SV, TEXT("Input"), 0.5f);
			Runner->Tick(Dt, 3);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("All children fail: tree stays in Idle")));
			ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Idle clip still on the output pose")));
		}

		// Gait = Run: LoopWalk's enter condition fails, selection falls through to LoopRun
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->SetRaw(SV, TEXT("Gait"), GaitType(), { static_cast<uint8>(EUAFGait::Run) });
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f));
			Runner->Set<float>(SV, TEXT("Input"), 0.5f);
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(11.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Loop Run selected")));
			ASSERT_THAT(IsNear(11.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));
		}
	}

	// CovID: G3-014 - Only states on the active root-to-leaf path run tasks (Group holds no tasks)
	TEST_METHOD(GroupsVsStates_OnlyActivePathRunsTasks)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_ActivePath"), { TEXT("RootTick"), TEXT("LoopTick"), TEXT("BreakTick") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		AddSetFloatTask(*Tree.Root, SV, TEXT("RootTick"), 1.0f, EStateTreeFunctionCallFrequency::OnTick);
		UStateTreeState& IdleGroup = Tree.Root->AddChildState(TEXT("Idle"), EStateTreeStateType::Group);
		UStateTreeState& IdleLoop = IdleGroup.AddChildState(TEXT("IdleLoop"));
		UStateTreeState& IdleBreak = IdleGroup.AddChildState(TEXT("IdleBreak"));
		AddAnimationTask(IdleLoop, IdleSeq, 0.0f);
		AddSetFloatTask(IdleLoop, SV, TEXT("LoopTick"), 1.0f, EStateTreeFunctionCallFrequency::OnTick);
		AddSetFloatTask(IdleBreak, SV, TEXT("BreakTick"), 1.0f, EStateTreeFunctionCallFrequency::OnTick);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("RootTick"));
		Runner->Watch<float>(SV, TEXT("LoopTick"));
		Runner->Watch<float>(SV, TEXT("BreakTick"));
		Runner->Tick(Dt, 2);
		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			Runner->Set<float>(SV, TEXT("RootTick"), 0.0f);
			Runner->Set<float>(SV, TEXT("LoopTick"), 0.0f);
			Runner->Set<float>(SV, TEXT("BreakTick"), 0.0f);
			Runner->Tick(Dt);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("RootTick")), 1.e-4f, TEXT("Ancestor on the active path ticks")));
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("LoopTick")), 1.e-4f, TEXT("Active leaf ticks")));
			ASSERT_THAT(IsNear(0.0f, Runner->GetFloat(TEXT("BreakTick")), 1.e-4f, TEXT("Inactive sibling never ticks")));
		}
	}

	// CovID: G3-015 - Try Select Children In Order: the first passing child is the entry state
	TEST_METHOD(ChildOrder_DeterminesEntryState)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* LoopSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* BreakSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 2.0f, true);

		auto EntryState = [&](bool bBreakFirst) -> float
		{
			UUAFSharedVariables* SV = MakeFloatSV(bBreakFirst ? TEXT("SV_CovST_OrderB") : TEXT("SV_CovST_OrderA"), { TEXT("StateId") });
			FCoverageStateTree Tree = CreateStateTree(SV);
			Track(Tree.Asset);
			if (SV == nullptr || !Tree.IsValid())
			{
				return -1.0f;
			}
			UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
			auto AddLoop = [&]() { UStateTreeState& S = Idle.AddChildState(TEXT("IdleLoop")); AddAnimationTask(S, LoopSeq, 0.0f); AddSetFloatTask(S, SV, TEXT("StateId"), 1.0f); };
			auto AddBreak = [&]() { UStateTreeState& S = Idle.AddChildState(TEXT("IdleBreak")); AddAnimationTask(S, BreakSeq, 0.0f); AddSetFloatTask(S, SV, TEXT("StateId"), 2.0f); };
			if (bBreakFirst) { AddBreak(); AddLoop(); } else { AddLoop(); AddBreak(); }
			TUniquePtr<FCoverageRunner> Runner;
			if (!Launch(Tree, SV, Mesh, Runner).IsEmpty())
			{
				return -1.0f;
			}
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 2);
			return Runner->GetFloat(TEXT("StateId"));
		};

		ASSERT_THAT(IsNear(1.0f, EntryState(false), 1.e-4f, TEXT("Idle Loop listed first is the entry")));
		ASSERT_THAT(IsNear(2.0f, EntryState(true), 1.e-4f, TEXT("Reordered: Idle Break listed first becomes the entry")));
	}

	// CovID: G3-017 - A transition on a parent state fires from whichever child is active
	TEST_METHOD(TransitionOnParent_FiresFromAnyChild)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* MoveSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 3.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_ParentTransition"), { TEXT("InputAmount"), TEXT("Break"), TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
		UStateTreeState& Moving = Tree.Root->AddChildState(TEXT("Moving"));
		UStateTreeState& IdleLoop = Idle.AddChildState(TEXT("IdleLoop"));
		UStateTreeState& IdleBreak = Idle.AddChildState(TEXT("IdleBreak"));
		AddAnimationTask(Idle, IdleSeq, 0.0f);
		AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Moving).Conditions, Idle, SV, TEXT("InputAmount"), UE::StateTree::EComparisonOperator::Greater, 0.1);
		AddSetFloatTask(IdleLoop, SV, TEXT("StateId"), 1.0f);
		AddFloatCompare(AddTransition(IdleLoop, EStateTreeTransitionTrigger::OnTick, &IdleBreak).Conditions, IdleLoop, SV, TEXT("Break"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddSetFloatTask(IdleBreak, SV, TEXT("StateId"), 2.0f);
		AddAnimationTask(Moving, MoveSeq, 0.0f);
		AddSetFloatTask(Moving, SV, TEXT("StateId"), 3.0f);

		// From Idle Break
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f));
			Runner->Set<float>(SV, TEXT("Break"), 1.0f);
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("In Idle Break")));
			Runner->Set<float>(SV, TEXT("InputAmount"), 0.5f);
			Runner->Tick(Dt);
			ASSERT_THAT(IsNear(3.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Idle -> Moving fires from Idle Break")));
		}
		// From Idle Loop
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f));
			Runner->Set<float>(SV, TEXT("InputAmount"), 0.5f);
			Runner->Tick(Dt);
			ASSERT_THAT(IsNear(3.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Idle -> Moving fires from Idle Loop")));
		}
	}

	// CovID: G3-018 - Transition priority: Critical beats Normal regardless of depth; equal priorities resolve leaf-first, then list order
	TEST_METHOD(TransitionPriority_CriticalWins_TiesLeafFirstThenListOrder)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);

		enum class EVariant : uint8 { ParentCritical, LeafVsParentEqual, SameStateEqual };
		auto Winner = [&](EVariant InVariant) -> float
		{
			UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Priority"), { TEXT("X"), TEXT("StateId") });
			FCoverageStateTree Tree = CreateStateTree(SV);
			Track(Tree.Asset);
			if (SV == nullptr || !Tree.IsValid())
			{
				return -1.0f;
			}
			UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
			UStateTreeState& Leaf = Idle.AddChildState(TEXT("IdleLoop"));
			UStateTreeState& TargetA = Tree.Root->AddChildState(TEXT("A"));
			UStateTreeState& TargetB = Tree.Root->AddChildState(TEXT("B"));
			AddAnimationTask(Idle, IdleSeq, 0.0f);
			AddSetFloatTask(Leaf, SV, TEXT("StateId"), 1.0f);
			AddSetFloatTask(TargetA, SV, TEXT("StateId"), 2.0f);
			AddSetFloatTask(TargetB, SV, TEXT("StateId"), 3.0f);
			const UE::StateTree::EComparisonOperator Op = UE::StateTree::EComparisonOperator::Greater;
			switch (InVariant)
			{
			case EVariant::ParentCritical:
				AddFloatCompare(AddTransition(Leaf, EStateTreeTransitionTrigger::OnTick, &TargetA, EStateTreeTransitionPriority::Normal).Conditions, Leaf, SV, TEXT("X"), Op, 0.5);
				AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &TargetB, EStateTreeTransitionPriority::Critical).Conditions, Idle, SV, TEXT("X"), Op, 0.5);
				break;
			case EVariant::LeafVsParentEqual:
				AddFloatCompare(AddTransition(Leaf, EStateTreeTransitionTrigger::OnTick, &TargetA, EStateTreeTransitionPriority::Normal).Conditions, Leaf, SV, TEXT("X"), Op, 0.5);
				AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &TargetB, EStateTreeTransitionPriority::Normal).Conditions, Idle, SV, TEXT("X"), Op, 0.5);
				break;
			case EVariant::SameStateEqual:
				AddFloatCompare(AddTransition(Leaf, EStateTreeTransitionTrigger::OnTick, &TargetB, EStateTreeTransitionPriority::Normal).Conditions, Leaf, SV, TEXT("X"), Op, 0.5);
				AddFloatCompare(AddTransition(Leaf, EStateTreeTransitionTrigger::OnTick, &TargetA, EStateTreeTransitionPriority::Normal).Conditions, Leaf, SV, TEXT("X"), Op, 0.5);
				break;
			}
			TUniquePtr<FCoverageRunner> Runner;
			if (!Launch(Tree, SV, Mesh, Runner).IsEmpty())
			{
				return -1.0f;
			}
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 2);
			if (!FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 1.0f))
			{
				return -2.0f;
			}
			Runner->Set<float>(SV, TEXT("X"), 1.0f);
			Runner->Tick(Dt);
			return Runner->GetFloat(TEXT("StateId"));
		};

		ASSERT_THAT(IsNear(3.0f, Winner(EVariant::ParentCritical), 1.e-4f, TEXT("Critical on the parent beats Normal on the leaf")));
		ASSERT_THAT(IsNear(2.0f, Winner(EVariant::LeafVsParentEqual), 1.e-4f, TEXT("Equal priority: transitions are visited leaf to root, leaf wins")));
		ASSERT_THAT(IsNear(3.0f, Winner(EVariant::SameStateEqual), 1.e-4f, TEXT("Equal priority on one state: first in the list wins")));
	}

	// CovID: G3-019 - Transition Delay + Random Variance: fire time in [Delay - Var, Delay + Var], re-rolled per entry
	TEST_METHOD(TransitionDelay_RandomVariance_RerolledPerEntry)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* IdleSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Delay"), { TEXT("Go"), TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& A = Tree.Root->AddChildState(TEXT("A"));
		UStateTreeState& B = Tree.Root->AddChildState(TEXT("B"));
		AddAnimationTask(*Tree.Root, IdleSeq, 0.0f);
		AddSetFloatTask(A, SV, TEXT("StateId"), 1.0f);
		FStateTreeTransition& AToB = AddTransition(A, EStateTreeTransitionTrigger::OnTick, &B);
		AToB.bDelayTransition = true;
		AToB.DelayDuration = 1.0f;
		AToB.DelayRandomVariance = 0.5f;
		AddFloatCompare(AToB.Conditions, A, SV, TEXT("Go"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddSetFloatTask(B, SV, TEXT("StateId"), 2.0f);
		AddTransition(B, EStateTreeTransitionTrigger::OnTick, &A);

		constexpr float StepDt = 1.0f / 60.0f;
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Set<float>(SV, TEXT("Go"), 1.0f);
			TArray<float> Durations;
			float TimeInA = 0.0f;
			float Previous = 0.0f;
			for (int32 Frame = 0; Frame < 2400 && Durations.Num() < 15; ++Frame)
			{
				Runner->Tick(StepDt);
				const float State = Runner->GetFloat(TEXT("StateId"));
				if (FMath::IsNearlyEqual(State, 1.0f))
				{
					TimeInA += StepDt;
				}
				else if (FMath::IsNearlyEqual(State, 2.0f) && FMath::IsNearlyEqual(Previous, 1.0f))
				{
					Durations.Add(TimeInA);
					TimeInA = 0.0f;
				}
				Previous = State;
			}
			ASSERT_THAT(IsTrue(Durations.Num() >= 15, *FString::Printf(TEXT("Delayed transition cycled %d times"), Durations.Num())));
			float Min = TNumericLimits<float>::Max();
			float Max = 0.0f;
			for (const float Duration : Durations)
			{
				ASSERT_THAT(IsTrue(Duration >= 0.5f - 3.0f * StepDt && Duration <= 1.5f + 3.0f * StepDt, *FString::Printf(TEXT("Delay %.3f s outside [0.5, 1.5]"), Duration)));
				Min = FMath::Min(Min, Duration);
				Max = FMath::Max(Max, Duration);
			}
			ASSERT_THAT(IsTrue(Max - Min > 0.1f, *FString::Printf(TEXT("Delay re-rolls per entry (min %.3f max %.3f)"), Min, Max)));
		}

		// Dropping the condition while the delay is pending: the State Tree runtime does not re-test conditions when a
		// delayed transition expires (FStateTreeExecutionContext::TriggerTransitions, ExpiredTransitionsDelayed), so it
		// still fires. Docs mismatch: the plan row (DOC-128/DOC-392) expects the pending transition to be cancelled.
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(StepDt, 2);
			Runner->Set<float>(SV, TEXT("Go"), 1.0f);
			Runner->Tick(StepDt, 6);
			Runner->Set<float>(SV, TEXT("Go"), 0.0f);
			bool bEnteredB = false;
			for (int32 Frame = 0; Frame < 120; ++Frame)
			{
				Runner->Tick(StepDt);
				bEnteredB |= FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 2.0f);
			}
			ASSERT_THAT(IsTrue(bEnteredB, TEXT("A pending delayed transition fires even after its condition dropped")));
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Back in A with the condition false: no new delay starts")));
		}
	}

	// CovID: G3-023 - The UAF Animation task's Default Transition Blend is the inter-state blend
	TEST_METHOD(AnimationTask_DefaultTransitionBlendDrivesStateBlend)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* SeqA = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 0.0f, true);
		UAnimSequence* SeqB = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_TaskBlend"), { TEXT("Go") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& A = Tree.Root->AddChildState(TEXT("A"));
		UStateTreeState& B = Tree.Root->AddChildState(TEXT("B"));
		AddAnimationTask(A, SeqA, 0.0f);
		AddFloatCompare(AddTransition(A, EStateTreeTransitionTrigger::OnTick, &B).Conditions, A, SV, TEXT("Go"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddAnimationTask(B, SeqB, /*BlendTime=*/0.4f);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		constexpr float StepDt = 0.05f;
		Runner->Tick(StepDt, 2);
		ASSERT_THAT(IsNear(0.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));
		Runner->Set<float>(SV, TEXT("Go"), 1.0f);
		TArray<float> Weights;
		for (int32 Frame = 0; Frame < 12; ++Frame)
		{
			Runner->Tick(StepDt);
			Weights.Add(Runner->ReadMarkerOr(-1.0f));
		}
		for (int32 Index = 1; Index < Weights.Num(); ++Index)
		{
			ASSERT_THAT(IsTrue(Weights[Index] >= Weights[Index - 1] - 1.e-4f, TEXT("Blend weight ramps monotonically")));
		}
		ASSERT_THAT(IsTrue(Weights[1] > 0.05f && Weights[1] < 0.6f, *FString::Printf(TEXT("Mid-blend 0.1 s into a 0.4 s blend: %.3f"), Weights[1])));
		ASSERT_THAT(IsTrue(Weights[3] > 0.4f && Weights[3] < 1.0f, *FString::Printf(TEXT("Still blending at 0.2 s: %.3f"), Weights[3])));
		ASSERT_THAT(IsTrue(Weights[9] > 0.99f, *FString::Printf(TEXT("Blend complete by 0.5 s: %.3f"), Weights[9])));
	}

	// CovID: G3-024 - The UAF Animation task never completes: On State Completed never fires; the clip holds its last frame
	TEST_METHOD(AnimationTask_NeverCompletes)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* OneShot = MakeMarkerSequence(Mesh->GetSkeleton(), 0.5f, 1.0f, /*bLoop=*/false);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_NeverCompletes"), { TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& Play = Tree.Root->AddChildState(TEXT("Play"));
		UStateTreeState& Done = Tree.Root->AddChildState(TEXT("Done"));
		AddAnimationTask(Play, OneShot, 0.0f, UE::UAF::EAnimAssetLoopMode::Auto);
		AddTransition(Play, EStateTreeTransitionTrigger::OnStateCompleted, &Done);
		AddSetFloatTask(Done, SV, TEXT("StateId"), 2.0f);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("StateId"));
		for (int32 Frame = 0; Frame < 45; ++Frame)
		{
			Runner->Tick(Dt);
			ASSERT_THAT(IsNear(0.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("On State Completed never fires")));
		}
		ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("The one-shot clip is still the output")));
		ASSERT_THAT(IsNear(0.5f, Runner->ReadTimeOr(-1.0f), 0.02f, TEXT("Holding the last frame after 3x the clip length")));
	}

	// CovID: G3-025 - Leaving a state does not stop its animation: the next state (no animation task) plays over it
	TEST_METHOD(LeavingState_DoesNotStopAnimation)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* SeqA = MakeMarkerSequence(Mesh->GetSkeleton(), 3.0f, 1.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_LeaveState"), { TEXT("Go"), TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& A = Tree.Root->AddChildState(TEXT("A"));
		UStateTreeState& B = Tree.Root->AddChildState(TEXT("B"));
		AddAnimationTask(A, SeqA, 0.0f);
		AddSetFloatTask(A, SV, TEXT("StateId"), 1.0f);
		AddFloatCompare(AddTransition(A, EStateTreeTransitionTrigger::OnTick, &B).Conditions, A, SV, TEXT("Go"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddSetFloatTask(B, SV, TEXT("StateId"), 2.0f);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("StateId"));
		Runner->Tick(Dt, 3);
		Runner->Set<float>(SV, TEXT("Go"), 1.0f);
		Runner->Tick(Dt);
		ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("B entered")));
		const float TimeAtExit = Runner->ReadTimeOr(-1.0f);
		Runner->Tick(Dt, 10);
		ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Previous clip still the output (no T-pose / null pose)")));
		ASSERT_THAT(IsNear(TimeAtExit + 10.0f * Dt, Runner->ReadTimeOr(-1.0f), 0.01f, TEXT("Previous clip keeps playing under the new state")));
	}

	// CovID: G3-027 - Tasks run in list order: a Set Variable after the animation task is not seen by its chooser
	TEST_METHOD(TasksRunInListOrder_ChooserSeesOldValue)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* WalkSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* RunSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 2.0f, true);

		auto Picked = [&](bool bSetVariableFirst) -> float
		{
			UUAFSharedVariables* SV = Track(CreateSharedVariables(bSetVariableFirst ? TEXT("SV_CovST_OrderSetFirst") : TEXT("SV_CovST_OrderAnimFirst")));
			if (SV == nullptr || !AddVar(SV, TEXT("Gait"), GaitType(), TEXT("Walk")))
			{
				return -1.0f;
			}
			UUAFRigVMAssetLibrary::RecompileVM(SV);

			UUAFAnimChooserTable* Chooser = NewChooserTable();
			AddAssetRow(Chooser, WalkSeq);
			AddAssetRow(Chooser, RunSeq);
			FEnumColumn& Column = AddColumn<FEnumColumn>(Chooser);
			Column.InputValue = MakeAnimParam<FEnumAnimProperty>(SV, TEXT("Gait"));
			Column.RowValues = { EnumCell(EUAFGait::Walk), EnumCell(EUAFGait::Run) };

			FCoverageStateTree Tree = CreateStateTree(SV);
			Track(Tree.Asset);
			if (!Tree.IsValid())
			{
				return -1.0f;
			}
			UStateTreeState& S = Tree.Root->AddChildState(TEXT("Loop"));
			if (bSetVariableFirst)
			{
				AddSetGaitTask(S, SV, TEXT("Gait"), EUAFGait::Run);
				AddAnimNodeTask(S, MakeChooserPlayerDesc(Chooser, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), 0.0f);
			}
			else
			{
				AddAnimNodeTask(S, MakeChooserPlayerDesc(Chooser, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), 0.0f);
				AddSetGaitTask(S, SV, TEXT("Gait"), EUAFGait::Run);
			}
			TUniquePtr<FCoverageRunner> Runner;
			if (!Launch(Tree, SV, Mesh, Runner).IsEmpty())
			{
				return -1.0f;
			}
			Runner->Tick(Dt, 3);
			return Runner->ReadMarkerOr(-1.0f);
		};

		ASSERT_THAT(IsNear(1.0f, Picked(false), 1.e-3f, TEXT("[Animation, Set Gait=Run]: the chooser sees Walk")));
		ASSERT_THAT(IsNear(2.0f, Picked(true), 1.e-3f, TEXT("[Set Gait=Run, Animation]: the chooser sees Run")));
	}

	// CovID: G3-028 - UAF Set Variable task timings: On Enter / On Tick / On Exit write; On Completed never (animation task never completes)
	TEST_METHOD(SetVariableTask_CallFrequencies)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Seq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_SetVarTimings"), { TEXT("Leave"), TEXT("EnterW"), TEXT("TickW"), TEXT("CompletedW"), TEXT("ExitW") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& S = Tree.Root->AddChildState(TEXT("S"));
		UStateTreeState& T = Tree.Root->AddChildState(TEXT("T"));
		AddAnimationTask(S, Seq, 0.0f);
		AddSetFloatTask(S, SV, TEXT("EnterW"), 1.0f, EStateTreeFunctionCallFrequency::OnEnter);
		AddSetFloatTask(S, SV, TEXT("TickW"), 1.0f, EStateTreeFunctionCallFrequency::OnTick);
		AddSetFloatTask(S, SV, TEXT("CompletedW"), 1.0f, EStateTreeFunctionCallFrequency::OnCompleted);
		AddSetFloatTask(S, SV, TEXT("ExitW"), 1.0f, EStateTreeFunctionCallFrequency::OnExit);
		AddFloatCompare(AddTransition(S, EStateTreeTransitionTrigger::OnTick, &T).Conditions, S, SV, TEXT("Leave"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		// T keeps running (a task-less state completes at once and the tree would restart into S)
		AddSetFloatTask(T, SV, TEXT("Leave"), 1.0f);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		const TCHAR* Names[] = { TEXT("EnterW"), TEXT("TickW"), TEXT("CompletedW"), TEXT("ExitW") };
		for (const TCHAR* Name : Names)
		{
			Runner->Watch<float>(SV, Name);
		}
		int32 Counts[4] = { 0, 0, 0, 0 };
		FString Trace;
		auto Step = [&](bool bLeave)
		{
			for (const TCHAR* Name : Names)
			{
				Runner->Set<float>(SV, Name, 0.0f);
			}
			if (bLeave)
			{
				Runner->Set<float>(SV, TEXT("Leave"), 1.0f);
			}
			Runner->Tick(Dt);
			for (int32 Index = 0; Index < 4; ++Index)
			{
				Counts[Index] += FMath::IsNearlyEqual(Runner->GetFloat(Names[Index]), 1.0f) ? 1 : 0;
				Trace += FString::Printf(TEXT("%.0f"), Runner->GetFloat(Names[Index]));
			}
			Trace += TEXT(" ");
		};
		// Frames 1-5 in S (frame 1 enters), frame 6 leaves to T, frames 7-8 in T
		for (int32 Frame = 0; Frame < 5; ++Frame)
		{
			Step(false);
		}
		Step(true);
		Step(false);
		Step(false);

		TestRunner->AddInfo(TEXT("Set Variable writes per frame (Enter Tick Completed Exit): ") + Trace);
		ASSERT_THAT(AreEqual(FString(), Runner->MissedWatches(), TEXT("Every frame was read")));
		ASSERT_THAT(AreEqual(1, Counts[0], *(TEXT("On Enter writes once: ") + Trace)));
		// On Tick runs on every tick the state is active, including the entry frame and the frame it exits on (frames 1-6)
		ASSERT_THAT(AreEqual(6, Counts[1], *FString::Printf(TEXT("On Tick writes once per active tick (got %d): %s"), Counts[1], *Trace)));
		ASSERT_THAT(AreEqual(0, Counts[2], TEXT("On Completed never writes alongside an animation task")));
		ASSERT_THAT(AreEqual(1, Counts[3], TEXT("On Exit writes once")));
	}

	// CovID: G3-011 - In Branch Window: true only inside a matching window (parent-tag query matches, child-tag query does
	// not), and still true while the window's clip blends out under a new clip
	TEST_METHOD(InBranchWindow_InsideWindowParentTagAndBlendOut)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		const FGameplayTag ExitStop = CovTag(TEXT("Cov.Exit.Stop"));
		const FGameplayTag ExitStopLeft = CovTag(TEXT("Cov.Exit.Stop.Left"));
		const FGameplayTag ExitStopLeftInner = CovTag(TEXT("Cov.Exit.Stop.Left.Inner"));
		ASSERT_THAT(IsTrue(ExitStop.IsValid() && ExitStopLeft.IsValid() && ExitStopLeftInner.IsValid()));

		UAnimSequence* WindowSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);
		AddBranchWindow(WindowSeq, ExitStopLeft, 0.5f, 0.5f);
		UAnimSequence* OtherSeq = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 2.0f, true);

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_BranchWindow"), { TEXT("Go"), TEXT("HitParent"), TEXT("HitChild") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));

		// A parent state plays the clip; its children probe the condition every frame without re-entering the parent:
		// Probe -> HitParent (query Cov.Exit.Stop) / HitChild (query Cov.Exit.Stop.Left.Inner, Critical); Hit* -> Probe
		auto AddProbes = [&](UStateTreeState& InParent, const TCHAR* InSuffix)
		{
			UStateTreeState& Probe = InParent.AddChildState(*FString::Printf(TEXT("Probe%s"), InSuffix));
			UStateTreeState& HitParent = InParent.AddChildState(*FString::Printf(TEXT("HitParent%s"), InSuffix));
			UStateTreeState& HitChild = InParent.AddChildState(*FString::Printf(TEXT("HitChild%s"), InSuffix));
			AddInBranchWindow(AddTransition(Probe, EStateTreeTransitionTrigger::OnTick, &HitParent).Conditions, Probe, ExitStop);
			AddInBranchWindow(AddTransition(Probe, EStateTreeTransitionTrigger::OnTick, &HitChild, EStateTreeTransitionPriority::Critical).Conditions, Probe, ExitStopLeftInner);
			AddSetFloatTask(HitParent, SV, TEXT("HitParent"), 1.0f);
			AddTransition(HitParent, EStateTreeTransitionTrigger::OnTick, &Probe);
			AddSetFloatTask(HitChild, SV, TEXT("HitChild"), 1.0f);
			AddTransition(HitChild, EStateTreeTransitionTrigger::OnTick, &Probe);
		};
		UStateTreeState& Main = Tree.Root->AddChildState(TEXT("Main"));
		AddAnimationTask(Main, WindowSeq, 0.0f);
		AddProbes(Main, TEXT(""));
		UStateTreeState& Second = Tree.Root->AddChildState(TEXT("Second"));
		AddAnimationTask(Second, OtherSeq, /*BlendTime=*/1.0f);
		AddProbes(Second, TEXT("2"));
		// High: the probe children's Normal transitions are visited first (leaf to root) and would otherwise win every frame
		AddFloatCompare(AddTransition(Main, EStateTreeTransitionTrigger::OnTick, &Second, EStateTreeTransitionPriority::High).Conditions, Main, SV, TEXT("Go"), UE::StateTree::EComparisonOperator::Greater, 0.5);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("HitParent"));
		Runner->Watch<float>(SV, TEXT("HitChild"));

		// 0..0.6 s in Main: hits only while the clip is inside [0.5, 1.0]
		bool bHitOutside = false;
		bool bHitInside = false;
		bool bChildHit = false;
		FString Trace;
		for (int32 Frame = 0; Frame < 20; ++Frame)
		{
			Runner->Set<float>(SV, TEXT("HitParent"), 0.0f);
			Runner->Set<float>(SV, TEXT("HitChild"), 0.0f);
			Runner->Tick(Dt);
			const float ClipTime = Runner->ReadTimeOr(-1.0f);
			const bool bHit = FMath::IsNearlyEqual(Runner->GetFloat(TEXT("HitParent")), 1.0f);
			Trace += FString::Printf(TEXT("%.2f:%d "), ClipTime, bHit ? 1 : 0);
			bHitOutside |= bHit && ClipTime < 0.5f - 2.0f * Dt;
			bHitInside |= bHit && ClipTime >= 0.5f - 2.0f * Dt;
			bChildHit |= FMath::IsNearlyEqual(Runner->GetFloat(TEXT("HitChild")), 1.0f);
		}
		ASSERT_THAT(AreEqual(FString(), Runner->MissedWatches(), TEXT("Every frame was read")));
		ASSERT_THAT(IsTrue(bHitInside, *(TEXT("Window Cov.Exit.Stop.Left satisfies a Cov.Exit.Stop query inside the window: ") + Trace)));
		ASSERT_THAT(IsFalse(bHitOutside, *(TEXT("No hit before the window opens: ") + Trace)));
		ASSERT_THAT(IsFalse(bChildHit, TEXT("A child-tag query never matches the parent window")));

		// Switch to Second (1 s blend) while the clip is inside its window; the blending-out clip's window stays active
		Runner->Set<float>(SV, TEXT("Go"), 1.0f);
		Runner->Tick(Dt);
		bool bHitWhileBlendingOut = false;
		for (int32 Frame = 0; Frame < 4; ++Frame)
		{
			Runner->Set<float>(SV, TEXT("HitParent"), 0.0f);
			Runner->Tick(Dt);
			bHitWhileBlendingOut |= FMath::IsNearlyEqual(Runner->GetFloat(TEXT("HitParent")), 1.0f);
		}
		const float BlendMarker = Runner->ReadMarkerOr(-1.0f);
		ASSERT_THAT(IsTrue(BlendMarker > 1.01f && BlendMarker < 1.99f, *FString::Printf(TEXT("Window clip still blending out (marker %.3f)"), BlendMarker)));
		ASSERT_THAT(IsTrue(bHitWhileBlendingOut, TEXT("In Branch Window stays true while the source clip blends out")));

		// Past the window's end on the blending-out clip: no more hits
		Runner->Tick(Dt, 8);
		bool bHitAfter = false;
		for (int32 Frame = 0; Frame < 6; ++Frame)
		{
			Runner->Set<float>(SV, TEXT("HitParent"), 0.0f);
			Runner->Tick(Dt);
			bHitAfter |= FMath::IsNearlyEqual(Runner->GetFloat(TEXT("HitParent")), 1.0f);
		}
		ASSERT_THAT(AreEqual(FString(), Runner->MissedWatches(), TEXT("Every frame was read")));
		ASSERT_THAT(IsFalse(bHitAfter, TEXT("False once the window has closed")));
	}

	// CovID: G3-033 - Nested State Trees: an inner tree plays through the outer UAF Animation task, ticks inside it,
	// keeps its own variables, and restarts when the outer state is re-entered
	TEST_METHOD(NestedStateTree_TicksInsideOuterAndRestarts)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* InnerSeqA = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 5.0f, true);
		UAnimSequence* InnerSeqB = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 6.0f, true);
		UAnimSequence* OuterOther = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 9.0f, true);

		// The probes let each tree report what its own Local holds: a tree's Local lives on that tree's own instance, which the
		// test cannot read from outside, so a transition that tests Local and then writes a shared variable makes it observable
		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Nested"), { TEXT("InnerGo"), TEXT("OuterGo"), TEXT("OuterBack"), TEXT("InnerState"), TEXT("OuterState"),
			TEXT("InnerProbe"), TEXT("InnerLocalWritten"), TEXT("OuterProbe"), TEXT("OuterLocalUntouched") });
		ASSERT_THAT(IsNotNull(SV));

		FCoverageStateTree Inner = CreateStateTree(SV, TEXT("ST_CovInner"));
		Track(Inner.Asset);
		ASSERT_THAT(IsTrue(Inner.IsValid()));
		ASSERT_THAT(IsTrue(AddVar(Inner.Asset, TEXT("Local"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UStateTreeState& IA = Inner.Root->AddChildState(TEXT("InnerA"));
		UStateTreeState& IB = Inner.Root->AddChildState(TEXT("InnerB"));
		AddAnimationTask(IA, InnerSeqA, 0.0f);
		AddSetFloatTask(IA, SV, TEXT("InnerState"), 1.0f);
		{
			FStateTreeEditorNode& LocalWrite = AddEditorNode(IA.Tasks, &IA, FUAFStateTreeSetVariableTask::StaticStruct());
			FUAFStateTreeSetVariableTaskInstanceData& Data = LocalWrite.Instance.GetMutable<FUAFStateTreeSetVariableTaskInstanceData>();
			Data.Variable = FAnimNextVariableReference::FromName(TEXT("Local"), Inner.Asset);
			Data.Value.AddProperty(TEXT("Local"), EPropertyBagPropertyType::Float);
			Data.Value.SetValueFloat(TEXT("Local"), 7.0f);
		}
		AddFloatCompare(AddTransition(IA, EStateTreeTransitionTrigger::OnTick, &IB).Conditions, IA, SV, TEXT("InnerGo"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddAnimationTask(IB, InnerSeqB, 0.0f);
		AddSetFloatTask(IB, SV, TEXT("InnerState"), 2.0f);
		// Report: once probed, the inner tree reports whether its own Local holds the value its first state wrote
		UStateTreeState& IReport = Inner.Root->AddChildState(TEXT("InnerReport"));
		{
			FStateTreeTransition& ToReport = AddTransition(IA, EStateTreeTransitionTrigger::OnTick, &IReport);
			AddFloatCompare(ToReport.Conditions, IA, SV, TEXT("InnerProbe"), UE::StateTree::EComparisonOperator::Greater, 0.5);
			AddFloatCompare(ToReport.Conditions, IA, Inner.Asset, TEXT("Local"), UE::StateTree::EComparisonOperator::Greater, 6.5);
			AddSetFloatTask(IReport, SV, TEXT("InnerLocalWritten"), 1.0f);
		}
		ASSERT_THAT(IsTrue(CompileStateTree(Inner)));

		FCoverageStateTree Outer = CreateStateTree(SV, TEXT("ST_CovOuter"));
		Track(Outer.Asset);
		ASSERT_THAT(IsTrue(Outer.IsValid()));
		ASSERT_THAT(IsTrue(AddVar(Outer.Asset, TEXT("Local"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UStateTreeState& O1 = Outer.Root->AddChildState(TEXT("Outer1"));
		UStateTreeState& O2 = Outer.Root->AddChildState(TEXT("Outer2"));
		AddAnimNodeTask(O1, MakeStateTreeDesc(Inner.Asset), 0.0f);
		AddSetFloatTask(O1, SV, TEXT("OuterState"), 1.0f);
		AddFloatCompare(AddTransition(O1, EStateTreeTransitionTrigger::OnTick, &O2).Conditions, O1, SV, TEXT("OuterGo"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		AddAnimationTask(O2, OuterOther, 0.0f);
		AddSetFloatTask(O2, SV, TEXT("OuterState"), 2.0f);
		AddFloatCompare(AddTransition(O2, EStateTreeTransitionTrigger::OnTick, &O1).Conditions, O2, SV, TEXT("OuterBack"), UE::StateTree::EComparisonOperator::Greater, 0.5);
		// Report: once probed, the outer tree reports that its own Local still holds its default, so it was not written
		UStateTreeState& OReport = Outer.Root->AddChildState(TEXT("OuterReport"));
		{
			FStateTreeTransition& ToReport = AddTransition(O1, EStateTreeTransitionTrigger::OnTick, &OReport);
			AddFloatCompare(ToReport.Conditions, O1, SV, TEXT("OuterProbe"), UE::StateTree::EComparisonOperator::Greater, 0.5);
			AddFloatCompare(ToReport.Conditions, O1, Outer.Asset, TEXT("Local"), UE::StateTree::EComparisonOperator::Less, 0.5);
			AddSetFloatTask(OReport, SV, TEXT("OuterLocalUntouched"), 1.0f);
		}

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Outer, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("InnerState"));
		Runner->Watch<float>(SV, TEXT("OuterState"));
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("OuterState")), 1.e-4f));
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("InnerState")), 1.e-4f, TEXT("Inner tree started inside the outer task")));
		ASSERT_THAT(IsNear(5.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Outer blends into the inner tree's pose")));

		Runner->Set<float>(SV, TEXT("InnerGo"), 1.0f);
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("InnerState")), 1.e-4f, TEXT("Inner transitions fire while ticking inside the outer")));
		ASSERT_THAT(IsNear(6.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));

		Runner->Set<float>(SV, TEXT("OuterGo"), 1.0f);
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("OuterState")), 1.e-4f));
		ASSERT_THAT(IsNear(9.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));

		Runner->Set<float>(SV, TEXT("OuterGo"), 0.0f);
		Runner->Set<float>(SV, TEXT("InnerGo"), 0.0f);
		Runner->Set<float>(SV, TEXT("OuterBack"), 1.0f);
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("OuterState")), 1.e-4f, TEXT("Outer re-entered")));
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("InnerState")), 1.e-4f, TEXT("Inner tree restarts at its first state")));
		ASSERT_THAT(IsNear(5.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));

		// Inner variables are isolated: the inner tree's Local was written, the outer tree's same-named Local was not.
		// Each tree reports what its own Local holds through a shared variable, once probed
		Runner->Watch<float>(SV, TEXT("InnerLocalWritten"));
		Runner->Watch<float>(SV, TEXT("OuterLocalUntouched"));
		Runner->Set<float>(SV, TEXT("InnerProbe"), 1.0f);
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("InnerLocalWritten")), 1.e-4f, TEXT("Inner Local written by the inner tree")));
		ASSERT_THAT(IsNear(0.0f, Runner->GetFloat(TEXT("OuterLocalUntouched")), 1.e-4f, TEXT("The outer tree has not reported yet")));
		Runner->Set<float>(SV, TEXT("OuterProbe"), 1.0f);
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("OuterLocalUntouched")), 1.e-4f, TEXT("Outer Local untouched by the inner tree")));
	}

	// CovID: G3-034 - UAF State Tree schema rejects evaluators, utility considerations and Blueprint nodes
	TEST_METHOD(Schema_RejectsEvaluatorsUtilityAndBlueprintNodes)
	{
		using namespace UE::UAF::Coverage::StateTree;

		const UStateTreeAnimNextSchema* Schema = GetDefault<UStateTreeAnimNextSchema>();
		ASSERT_THAT(IsFalse(Schema->AllowEvaluators(), TEXT("Evaluators not allowed")));
		ASSERT_THAT(IsFalse(Schema->AllowUtilityConsiderations(), TEXT("Utility considerations not allowed")));
		ASSERT_THAT(IsFalse(Schema->IsClassAllowed(UStateTreeTaskBlueprintBase::StaticClass()), TEXT("Blueprint tasks not offered")));
		ASSERT_THAT(IsFalse(Schema->IsClassAllowed(UStateTreeConditionBlueprintBase::StaticClass()), TEXT("Blueprint conditions not offered")));
		ASSERT_THAT(IsTrue(Schema->IsStructAllowed(FUAFAnimationTask::StaticStruct())));
		ASSERT_THAT(IsTrue(Schema->IsStructAllowed(FUAFStateTreeSetVariableTask::StaticStruct())));
		ASSERT_THAT(IsTrue(Schema->IsStructAllowed(UE::UAF::StateTree::FUAFFloatCompareCondition::StaticStruct())));

		// Authored anyway (e.g. pasted): schema validation strips them before compile
		FCoverageStateTree Tree = CreateStateTree(nullptr, TEXT("ST_CovSchema"));
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& S = Tree.Root->AddChildState(TEXT("S"));
		AddEditorNode(Tree.EditorData->Evaluators, Tree.EditorData, FUAFTestEvaluator::StaticStruct());
		AddEditorNode(S.Considerations, &S, FStateTreeConstantConsideration::StaticStruct());
		TestRunner->AddExpectedMessage(TEXT("Resetting Evaluators due to current schema restrictions"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		TestRunner->AddExpectedMessage(TEXT("Resetting Utility Considerations"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		UStateTreeEditingSubsystem::ValidateStateTree(Tree.Asset->StateTree);
		ASSERT_THAT(AreEqual(0, Tree.EditorData->Evaluators.Num(), TEXT("Evaluators stripped")));
		ASSERT_THAT(AreEqual(0, S.Considerations.Num(), TEXT("Considerations stripped")));
		FString Log;
		ASSERT_THAT(IsTrue(CompileInnerStateTree(Tree, Log), *Log));
	}

	// CovID: G3-036 - Shared Variables import: a tree binding to variables of a Shared Variables asset it does not import
	TEST_METHOD(SharedVariables_ImportResolution)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Seq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Import"), { TEXT("Input"), TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));

		auto BuildTree = [&](FCoverageStateTree& OutTree)
		{
			// The tree does NOT import SV; its condition and task still bind to SV variables
			OutTree = CreateStateTree(nullptr);
			Track(OutTree.Asset);
			if (!OutTree.IsValid())
			{
				return false;
			}
			UStateTreeState& Idle = OutTree.Root->AddChildState(TEXT("Idle"));
			UStateTreeState& Moving = OutTree.Root->AddChildState(TEXT("Moving"));
			AddAnimationTask(Idle, Seq, 0.0f);
			AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
			AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Moving).Conditions, Idle, SV, TEXT("Input"), UE::StateTree::EComparisonOperator::Greater, 0.1);
			AddSetFloatTask(Moving, SV, TEXT("StateId"), 2.0f);
			return true;
		};

		// The host System imports SV: the tree's bindings resolve through the host chain, so the tree-level import is
		// not required (docs mismatch: DOC-053/DOC-049 say the bindings stay unresolved)
		FCoverageStateTree Tree;
		ASSERT_THAT(IsTrue(BuildTree(Tree)));
		FString Log;
		ASSERT_THAT(IsTrue(CompileInnerStateTree(Tree, Log), *Log));
		{
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
			Runner->Watch<float>(SV, TEXT("StateId"));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f));
			Runner->Set<float>(SV, TEXT("Input"), 0.5f);
			Runner->Tick(Dt);
			ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("StateId")), 1.e-4f, TEXT("Binding resolves through the importing System")));
		}

#if UAF_COVERAGE_KNOWN_BUGS
		// KNOWN BUG (G3-036): when nothing in the asset tree imports SV, compiling the tree reports no unresolved-binding
		// diagnostic and at runtime the condition silently uses its constant. Expected: a compile error.
		// Source: UUAFRigVMAssetEditorData::ValidateBindings only checks that the target variable exists on its own asset.
		{
			FCoverageStateTree Orphan;
			ASSERT_THAT(IsTrue(BuildTree(Orphan)));
			ASSERT_THAT(IsFalse(CompileInnerStateTree(Orphan, Log), TEXT("Unimported shared variable bindings fail the compile")));
		}
#endif
	}

	// CovID: G3-042 - Undo / redo of adding states, a task and a transition restores the exact structure
	TEST_METHOD(UndoRedo_StatesTasksTransitions)
	{
		using namespace UE::UAF::Coverage::StateTree;

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Undo"), { TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV, TEXT("ST_CovUndo"));
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState* Root = Tree.Root;
		ASSERT_THAT(AreEqual(0, Root->Children.Num()));

		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCov", "AddA", "Add A"));
			Root->Modify();
			Root->AddChildState(TEXT("A"));
		}
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCov", "AddB", "Add B"));
			Root->Modify();
			Root->AddChildState(TEXT("B"));
		}
		UStateTreeState* A = Root->Children[0];
		UStateTreeState* B = Root->Children[1];
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCov", "AddTask", "Add Task"));
			A->Modify();
			AddSetFloatTask(*A, SV, TEXT("StateId"), 1.0f);
		}
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCov", "AddTransition", "Add Transition"));
			A->Modify();
			A->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, B);
		}
		const FGuid TaskId = A->Tasks[0].ID;
		const FGuid TransitionId = A->Transitions[0].ID;

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(0, A->Transitions.Num(), TEXT("Undo transition")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(0, A->Tasks.Num(), TEXT("Undo task")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(1, Root->Children.Num(), TEXT("Undo state B")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(0, Root->Children.Num(), TEXT("Undo state A")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(2, Root->Children.Num(), TEXT("Redo both states")));
		ASSERT_THAT(IsTrue(Root->Children[0] == A && Root->Children[1] == B && A->Name == FName(TEXT("A")) && B->Name == FName(TEXT("B")), TEXT("Same state objects and names")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(A->Tasks.Num() == 1 && A->Tasks[0].ID == TaskId, TEXT("Redo task with its id")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(A->Transitions.Num() == 1 && A->Transitions[0].ID == TransitionId && A->Transitions[0].State.ID == B->ID, TEXT("Redo transition targeting B")));
		FString Log;
		ASSERT_THAT(IsTrue(CompileInnerStateTree(Tree, Log), *Log));
	}

	// CovID: G3-047 - A state with Required Event To Enter is only selected once the event is present
	TEST_METHOD(RequiredEventToEnter_OnlyEntersOnEvent)
	{
		using namespace UE::UAF::Coverage::StateTree;

		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Seq = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		const FGameplayTag GoEvent = CovTag(TEXT("Cov.StateTree.Go"));
		ASSERT_THAT(IsTrue(GoEvent.IsValid()));

		UUAFSharedVariables* SV = MakeFloatSV(TEXT("SV_CovST_Event"), { TEXT("StateId") });
		ASSERT_THAT(IsNotNull(SV));
		FCoverageStateTree Tree = CreateStateTree(SV);
		Track(Tree.Asset);
		ASSERT_THAT(IsTrue(Tree.IsValid()));
		UStateTreeState& A = Tree.Root->AddChildState(TEXT("A"));
		UStateTreeState& Gated = Tree.Root->AddChildState(TEXT("Gated"));
		AddAnimationTask(A, Seq, 0.0f);
		AddSetFloatTask(A, SV, TEXT("StateId"), 1.0f);
		{
			FStateTreeEditorNode& Sender = AddEditorNode(A.Tasks, &A, FUAFSendEventTask::StaticStruct());
			FUAFSendEventTask& Task = Sender.Node.GetMutable<FUAFSendEventTask>();
			Task.EventTag = GoEvent;
			Task.SendOnTick = 6;
		}
		AddTransition(A, EStateTreeTransitionTrigger::OnTick, &Gated);
		Gated.bHasRequiredEventToEnter = true;
		Gated.RequiredEventToEnter = FStateTreeEventDesc(GoEvent);
		AddSetFloatTask(Gated, SV, TEXT("StateId"), 2.0f);

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(Tree, SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("StateId"));
		int32 EnteredFrame = INDEX_NONE;
		for (int32 Frame = 1; Frame <= 12 && EnteredFrame == INDEX_NONE; ++Frame)
		{
			Runner->Tick(Dt);
			if (FMath::IsNearlyEqual(Runner->GetFloat(TEXT("StateId")), 2.0f))
			{
				EnteredFrame = Frame;
			}
		}
		ASSERT_THAT(IsTrue(EnteredFrame != INDEX_NONE, TEXT("Gated entered once the event was sent")));
		ASSERT_THAT(IsTrue(EnteredFrame >= 6 && EnteredFrame <= 8, *FString::Printf(TEXT("Not before the event (tick 6); entered at frame %d"), EnteredFrame)));
	}

	// CovID: G3-037 - State Tree structural edits are not compiled while PIE runs; they apply once PIE has ended
	// CovID: G3-038 - Variable edits on the same asset do recompile live during PIE (only the State Tree pass is skipped)
	TEST_METHOD(PIE_StateTreeCompileSkippedDuringPlay)
	{
		TSharedPtr<UE::UAF::Coverage::StateTree::FCoverageStateTree> Tree = MakeShared<UE::UAF::Coverage::StateTree::FCoverageStateTree>();
		TSharedPtr<int32> StatesBefore = MakeShared<int32>(0);
		TestCommandBuilder
			.Do(TEXT("Build and compile a tree, then start PIE"), [this, Tree, StatesBefore]()
			{
				// PIE under -nullrhi: ImGui cannot create its textures (unrelated to this test)
				TestRunner->AddExpectedError(TEXT("Failed to generate dynamic image resource"), EAutomationExpectedErrorFlags::Contains, -1);
				using namespace UE::UAF::Coverage::StateTree;
				*Tree = CreateStateTree(nullptr, TEXT("ST_CovPIE"));
				Track(Tree->Asset);
				ASSERT_THAT(IsTrue(Tree->IsValid()));
				Tree->Root->AddChildState(TEXT("A"));
				ASSERT_THAT(IsTrue(CompileStateTree(*Tree)));
				*StatesBefore = CountStateNodes(Tree->Asset->StateTree);
				ASSERT_THAT(IsFalse(UStateTreeEditingSubsystem::NeedsRecompile(Tree->Asset->StateTree)));
				GEditor->RequestPlaySession(FRequestPlaySessionParams());
			})
			.Until(TEXT("PIE running"), []() { return GEditor->IsPlaySessionInProgress(); }, FTimespan::FromSeconds(60))
			.Then(TEXT("Add a state and compile during PIE"), [this, Tree, StatesBefore]()
			{
				using namespace UE::UAF::Coverage::StateTree;
				ASSERT_THAT(IsTrue(GEditor->IsPlaySessionInProgress()));
				Tree->Root->AddChildState(TEXT("B"));
				ASSERT_THAT(IsTrue(Tree->Asset->FindVariableDescByName(TEXT("PIEVar")) == nullptr));
				ASSERT_THAT(IsTrue(AddVar(Tree->Asset, TEXT("PIEVar"), FAnimNextParamType::GetType<float>(), TEXT("4.0"))));
				UUAFRigVMAssetLibrary::RecompileVM(Tree->Asset);
				ASSERT_THAT(IsTrue(Tree->Asset->FindVariableDescByName(TEXT("PIEVar")) != nullptr, TEXT("Variable edit compiled live during PIE")));
				ASSERT_THAT(AreEqual(*StatesBefore, CountStateNodes(Tree->Asset->StateTree), TEXT("Compiled tree unchanged during PIE")));
				ASSERT_THAT(IsTrue(UStateTreeEditingSubsystem::NeedsRecompile(Tree->Asset->StateTree), TEXT("Edit still pending")));
				GEditor->RequestEndPlayMap();
			})
			.Until(TEXT("PIE ended"), []() { return !GEditor->IsPlaySessionInProgress(); }, FTimespan::FromSeconds(60))
			.Then(TEXT("Recompile after PIE applies the edit"), [this, Tree, StatesBefore]()
			{
				using namespace UE::UAF::Coverage::StateTree;
				ASSERT_THAT(IsTrue(CompileStateTree(*Tree)));
				ASSERT_THAT(AreEqual(*StatesBefore + 1, CountStateNodes(Tree->Asset->StateTree), TEXT("New state compiled after PIE")));
				ASSERT_THAT(IsFalse(UStateTreeEditingSubsystem::NeedsRecompile(Tree->Asset->StateTree)));
			});
	}

	// Text signature of a tree's authored structure: states, task types, Set Variable targets, transitions and condition bindings
	static FString DescribeTree(const UAnimNextStateTree* InAsset)
	{
		const UStateTreeEditorData* EditorData = InAsset && InAsset->StateTree ? Cast<UStateTreeEditorData>(InAsset->StateTree->EditorData) : nullptr;
		if (EditorData == nullptr)
		{
			return TEXT("<no editor data>");
		}
		FString Out;
		auto DescribeBinding = [](const FBindableValueBase* InBindable) -> FString
		{
			const FUAFPropertyBinding* Binding = InBindable ? InBindable->GetBinding() : nullptr;
			return Binding ? FString::Printf(TEXT("%s@%s"), *Binding->SourceVariable.GetName().ToString(), *GetPathNameSafe(Binding->SourceVariable.GetObject())) : FString(TEXT("unbound"));
		};
		EditorData->VisitHierarchy([&Out, &DescribeBinding](UStateTreeState& State, UStateTreeState* Parent)
		{
			Out += FString::Printf(TEXT("[%s<%s type=%d]"), *State.Name.ToString(), Parent ? *Parent->Name.ToString() : TEXT("-"), static_cast<int32>(State.Type));
			for (const FStateTreeEditorNode& Task : State.Tasks)
			{
				Out += FString::Printf(TEXT(" T:%s"), *GetNameSafe(Task.Node.GetScriptStruct()));
				if (const FUAFStateTreeSetVariableTaskInstanceData* Data = Task.Instance.GetPtr<FUAFStateTreeSetVariableTaskInstanceData>())
				{
					Out += FString::Printf(TEXT("(%s@%s)"), *Data->Variable.GetName().ToString(), *GetPathNameSafe(Data->Variable.GetObject()));
				}
			}
			for (const FStateTreeTransition& Transition : State.Transitions)
			{
				Out += FString::Printf(TEXT(" X:%s/%d/%d"), *Transition.State.Name.ToString(), static_cast<int32>(Transition.Trigger), static_cast<int32>(Transition.Priority));
				for (const FStateTreeEditorNode& Condition : Transition.Conditions)
				{
					Out += FString::Printf(TEXT(" C:%s"), *GetNameSafe(Condition.Node.GetScriptStruct()));
					if (const UE::UAF::StateTree::FUAFFloatCompareCondition* Float = Condition.Node.GetPtr<UE::UAF::StateTree::FUAFFloatCompareCondition>())
					{
						Out += FString::Printf(TEXT("(%s %d %.2f)"), *DescribeBinding(&Float->Value), static_cast<int32>(Float->Operator), Float->CompareValue.GetConstantValue());
					}
				}
			}
			return EStateTreeVisitor::Continue;
		});
		return Out;
	}

	// CovID: G3-040 - Save, unload and reload a UAF State Tree: states, transitions, tasks and binding paths survive; it compiles clean
	TEST_METHOD(SaveReload_PreservesStructureAndBindings)
	{
		using namespace UE::UAF::Coverage::StateTree;

		// Unloads the packages and deletes the folder when the test ends, pass or fail
		const UE::UAF::Coverage::FScopedCoverageContentFolder Folder(TEXT("/Game/__CovTest/StateTree"));
		const FString SVPackageName = Folder.GetPackageName(TEXT("SV_CovSaveReload"));
		const FString STPackageName = Folder.GetPackageName(TEXT("ST_CovSaveReload"));
		const FString SVFile = Folder.GetFilename(SVPackageName);
		const FString STFile = Folder.GetFilename(STPackageName);

		UPackage* SVPackage = CreatePackage(*SVPackageName);
		UUAFSharedVariables* SV = Cast<UUAFSharedVariables>(NewObject<UUAFSharedVariablesFactory>(GetTransientPackage())->FactoryCreateNew(
			UUAFSharedVariables::StaticClass(), SVPackage, TEXT("SV_CovSaveReload"), RF_Public | RF_Standalone, nullptr, GWarn));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Speed"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("StateId"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		UPackage* STPackage = CreatePackage(*STPackageName);
		FCoverageStateTree Tree;
		Tree.Asset = Cast<UAnimNextStateTree>(static_cast<UFactory*>(NewObject<UAnimNextStateTreeFactory>(GetTransientPackage()))->FactoryCreateNew(
			UAnimNextStateTree::StaticClass(), STPackage, TEXT("ST_CovSaveReload"), RF_Public | RF_Standalone, nullptr, GWarn));
		ASSERT_THAT(IsNotNull(Tree.Asset));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Tree.Asset, SV)));
		Tree.EditorData = Cast<UStateTreeEditorData>(Tree.Asset->StateTree->EditorData);
		Tree.Root = Tree.EditorData->SubTrees[0];
		UStateTreeState& Idle = Tree.Root->AddChildState(TEXT("Idle"));
		UStateTreeState& Walk = Tree.Root->AddChildState(TEXT("Walk"));
		UStateTreeState& Run = Tree.Root->AddChildState(TEXT("Run"));
		AddSetFloatTask(Idle, SV, TEXT("StateId"), 1.0f);
		AddSetFloatTask(Walk, SV, TEXT("StateId"), 2.0f);
		AddSetFloatTask(Run, SV, TEXT("StateId"), 3.0f, EStateTreeFunctionCallFrequency::OnTick);
		AddFloatCompare(AddTransition(Idle, EStateTreeTransitionTrigger::OnTick, &Walk).Conditions, Idle, SV, TEXT("Speed"), UE::StateTree::EComparisonOperator::Greater, 10.0);
		AddFloatCompare(AddTransition(Walk, EStateTreeTransitionTrigger::OnTick, &Run, EStateTreeTransitionPriority::High).Conditions, Walk, SV, TEXT("Speed"), UE::StateTree::EComparisonOperator::GreaterOrEqual, 300.0);
		AddFloatCompare(AddTransition(Run, EStateTreeTransitionTrigger::OnTick, &Idle).Conditions, Run, SV, TEXT("Speed"), UE::StateTree::EComparisonOperator::Less, 1.0);
		ASSERT_THAT(IsTrue(CompileStateTree(Tree)));
		const FString Before = DescribeTree(Tree.Asset);
		const FString AssetPath = Tree.Asset->GetPathName();

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		ASSERT_THAT(IsTrue(UPackage::SavePackage(SVPackage, SV, *SVFile, SaveArgs), TEXT("Shared Variables saved")));
		ASSERT_THAT(IsTrue(UPackage::SavePackage(STPackage, Tree.Asset, *STFile, SaveArgs), TEXT("State Tree saved")));
		ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*STFile)));

		Tree = FCoverageStateTree();
		const TArray<UPackage*> ToUnload = { STPackage };
		ASSERT_THAT(IsTrue(UPackageTools::UnloadPackages(ToUnload), TEXT("State Tree package unloaded")));
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		ASSERT_THAT(IsNull(FindObject<UAnimNextStateTree>(nullptr, *AssetPath), TEXT("Unloaded")));

		UAnimNextStateTree* Reloaded = LoadObject<UAnimNextStateTree>(nullptr, *AssetPath);
		ASSERT_THAT(IsNotNull(Reloaded));
		const FString After = DescribeTree(Reloaded);
		ASSERT_THAT(AreEqual(Before, After, TEXT("Structure and binding paths identical after reload")));
		FCoverageStateTree ReloadedTree;
		ReloadedTree.Asset = Reloaded;
		ReloadedTree.EditorData = Cast<UStateTreeEditorData>(Reloaded->StateTree->EditorData);
		ReloadedTree.Root = ReloadedTree.EditorData ? ReloadedTree.EditorData->SubTrees[0].Get() : nullptr;
		FString Log;
		ASSERT_THAT(IsTrue(CompileInnerStateTree(ReloadedTree, Log), *Log));
		ASSERT_THAT(IsTrue(CompileStateTree(ReloadedTree), TEXT("Reloaded tree compiles clean")));
	}
};

} // namespace UE::UAF::Coverage::StateTree

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
