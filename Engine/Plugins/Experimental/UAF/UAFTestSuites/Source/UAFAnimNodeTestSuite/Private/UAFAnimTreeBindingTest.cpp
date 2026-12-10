// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
#include "Compilation/AnimNextRigVMAssetCompileContext.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFCallFunctionNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAFAnimTreeOutputTestData.h"
#include "UAFAnimTreeTestUtils.h"
#include "UAFCompilationScope.h"
#include "UncookedOnlyUtils.h"
#include "Param/ParamType.h"
#include "UObject/Package.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/AnimNextVariableReference.h"

namespace UE::UAF::Tests
{
	/**
	 * Friend of UUAFRigVMAssetEditorData.
	 *
	 * The binding walk and the mutate hook are both protected, and this test covers an override of
	 * them, so it needs the same access the compiler and the rename helpers have.
	 */
	struct FUAFAnimTreeBindingTestFixture
	{
		// The anim tree factory leaves this to the load path, so a test-built asset has to do it by hand
		// or the RigVM client has no outer and AddVariable asserts.
		static void Initialize(UUAFRigVMAssetEditorData& InEditorData)
		{
			InEditorData.Initialize(/*bRecompileVM*/ false);
		}

		// Reports each bound bindable's binding with the bindable's site, as variable rename and replace do
		static void ForEachPropertyBinding(
			const UUAFRigVMAssetEditorData& InEditorData,
			TFunctionRef<void(const FUAFPropertyBinding&, const UE::UAF::UncookedOnly::FUAFBindingSite&)> InVisitor)
		{
			InEditorData.ForEachBindingProperty<FBindableValueBase>(
				[&InVisitor](const FBindableValueBase& InBindable, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
				{
					if (const FUAFPropertyBinding* Binding = InBindable.GetBinding())
					{
						InVisitor(*Binding, InSite);
					}
				});
		}

		static bool MutateBindableAtSite(
			UUAFRigVMAssetEditorData& InEditorData,
			const UE::UAF::UncookedOnly::FUAFBindingSite& InSite,
			TFunctionRef<void(FBindableValueBase*)> InMutate)
		{
			return InEditorData.MutateBindableAtSite(InSite, InMutate, /*bSetupUndoRedo*/ false);
		}

		// Runs the compiler's binding validation, which reports into the asset's compile log
		static void ValidateBindings(const UUAFRigVMAssetEditorData& InEditorData)
		{
			const FAnimNextRigVMAssetCompileContext CompileContext(&InEditorData);
			InEditorData.ValidateBindings(CompileContext);
		}

		// Adds a function called InFunctionName with an int32 input called Input and a float output called ReturnValue.
		// Returns a reference to it, or an empty reference when the function can't be built.
		static FAnimNextFunctionReference AddFunctionWithInput(UUAFRigVMAssetEditorData& InEditorData, FName InFunctionName)
		{
			URigVMLibraryNode* FunctionNode = InEditorData.AddFunction(InFunctionName, /*bInMutable*/ false, /*bInSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);
			if (FunctionNode == nullptr)
			{
				return FAnimNextFunctionReference();
			}

			IRigVMClientHost* ClientHost = CastChecked<IRigVMClientHost>(&InEditorData);
			URigVMController* Controller = ClientHost->GetController(FunctionNode->GetContainedGraph());
			Controller->AddExposedPin(TEXT("Input"), ERigVMPinDirection::Input, TEXT("int32"), NAME_None, TEXT("3"), /*bSetupUndoRedo*/ false);
			Controller->AddExposedPin(TEXT("ReturnValue"), ERigVMPinDirection::Output, TEXT("float"), NAME_None, TEXT("1.0"), /*bSetupUndoRedo*/ false);

			// Validation reads the function's header from the function store, so it must hold the new pins
			ClientHost->GetRigVMClient()->UpdateGraphFunctionData(FunctionNode);

			const FRigVMGraphFunctionData* FunctionData = InEditorData.GraphFunctionStore.FindFunctionByName(InFunctionName);
			const UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(&InEditorData);
			return FunctionData != nullptr ? FAnimNextFunctionReference::FromHeader(FunctionData->Header, Asset) : FAnimNextFunctionReference();
		}
	};
}

namespace UE::UAF::AnimNode::Tests
{
	namespace
	{
		// Keep file-local helpers in here. A unity build merges the anim tree test files into one
		// translation unit, and anything declared directly in UE::UAF::AnimNode::Tests collides with
		// the sibling files. Shared helpers belong in UAFAnimTreeTestUtils.h instead.
		using FBindingFixture = UE::UAF::Tests::FUAFAnimTreeBindingTestFixture;

		// An anim tree with its editor data wired up, so the binding walk has a graph to visit.
		// The sibling graph tests build a graph directly under the asset; that shape is invisible to the
		// walk, which reads the graph the editor data owns.
		struct FTestAnimTreeWithEditorData
		{
			UUAFAnimTree* Asset = nullptr;
			UUAFAnimTree_EditorData* EditorData = nullptr;

			explicit FTestAnimTreeWithEditorData(bool bCreateGraph, FName InVariableName)
			{
				Asset = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
				EditorData = NewObject<UUAFAnimTree_EditorData>(Asset, TEXT("EditorData"), RF_Transient);
				Asset->SetEditorData(EditorData);
				FBindingFixture::Initialize(*EditorData);

				// A binding needs a variable that resolves, or FromName cannot stamp a Guid
				EditorData->AddVariable(InVariableName, FAnimNextParamType::GetType<float>(), TEXT(""),
					/*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);

				if (bCreateGraph)
				{
					EditorData->CreateNewGraph();
				}
			}

			UUAFRigVMAssetEditorData& AsBase() const
			{
				return *EditorData;
			}
		};

		// A scale play rate desc whose multiplier is bound to a variable, so the walk has something to report
		FUAFScalePlayRateNodeDesc MakeBoundScalePlayRateDesc(FName InVariableName, const UObject* InVariableOwner)
		{
			FUAFScalePlayRateNodeDesc Desc;

			FUAFPropertyBinding Binding;
			Binding.SourceType = EUAFBindingSourceType::Variable;
			Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariableName, InVariableOwner);
			Desc.PlayRateMultiplier.SetBinding(MoveTemp(Binding));

			return Desc;
		}

		// One reported binding site
		struct FReportedBinding
		{
			const UObject* OwningObject = nullptr;
			FString PropertyPath;
		};

		// Collects every binding the editor data reports, the same way variable rename and replace find them
		TArray<FReportedBinding> CollectPropertyBindings(const UUAFRigVMAssetEditorData& InEditorData)
		{
			TArray<FReportedBinding> Reported;

			FBindingFixture::ForEachPropertyBinding(InEditorData,
				[&Reported](const FUAFPropertyBinding& InBinding, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
				{
					Reported.Add({ InSite.GetOwningObject(), InSite.PropertyPath });
				});

			return Reported;
		}

		// Runs the compiler's binding validation on InTree in its own compile scope.
		// Returns the number of messages of InSeverity that contain InText.
		int32 ValidateAndCountMessages(const FTestAnimTreeWithEditorData& InTree, const TCHAR* InText, EMessageSeverity::Type InSeverity)
		{
			// The scope owns the per-asset compile log and clears it when it ends
			UE::UAF::UncookedOnly::FCompilationScope Scope(FText::FromString(TEXT("ValidateAndCountMessages")));
			FBindingFixture::ValidateBindings(InTree.AsBase());

			int32 NumMessages = 0;
			for (const TSharedRef<FTokenizedMessage>& Message : UE::UAF::UncookedOnly::FCompilationScope::GetLogForObject(InTree.Asset).Messages)
			{
				NumMessages += Message->GetSeverity() == InSeverity && Message->ToText().ToString().Contains(InText) ? 1 : 0;
			}
			return NumMessages;
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_GraphNodeBindingsAreReported, "Animation.AnimNext.Editor.AnimTree.Bindings.GraphNodes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_GraphNodeBindingsAreReported::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraph* Graph = Tree.EditorData->GetGraph();
		if (!TestNotNull(TEXT("Editor data created a graph"), Graph))
		{
			return false;
		}

		// An empty graph reports nothing from the anim tree half of the walk
		TestEqual(TEXT("Empty graph reports no bindings"), CollectPropertyBindings(Tree.AsBase()).Num(), 0);

		const UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, MakeBoundScalePlayRateDesc(TEXT("Speed"), Tree.Asset));

		const TArray<FReportedBinding> Reported = CollectPropertyBindings(Tree.AsBase());
		if (!TestEqual(TEXT("The bound multiplier is reported once"), Reported.Num(), 1))
		{
			return false;
		}

		// The site has to point at the graph node, or MutateBindableAtSite cannot find the desc to write to
		TestEqual(TEXT("The site's owning object is the graph node"), Reported[0].OwningObject, static_cast<const UObject*>(Node));
		TestTrue(TEXT("The site's path names the bound property"), Reported[0].PropertyPath.Contains(TEXT("PlayRateMultiplier")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_InvalidFunctionCallIsReported, "Animation.AnimNext.Editor.AnimTree.Bindings.InvalidFunctionCall", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_InvalidFunctionCallIsReported::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraph* Graph = Tree.EditorData->GetGraph();
		if (!TestNotNull(TEXT("Editor data created a graph"), Graph))
		{
			return false;
		}

		FUAFCallFunctionNodeDesc Desc;
		Desc.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromEventName(
			UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("MissingFunction")), Tree.Asset));
		AddNode(*Graph, Desc);

		// The scope owns the per-asset compile log and clears it when it ends
		UE::UAF::UncookedOnly::FCompilationScope Scope(FText::FromString(TEXT("InvalidFunctionCallIsReported")));

		AddExpectedMessagePlain(TEXT("Function call '"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FBindingFixture::ValidateBindings(Tree.AsBase());

		int32 NumFunctionCallMessages = 0;
		int32 NumBindingMessages = 0;
		for (const TSharedRef<FTokenizedMessage>& Message : UE::UAF::UncookedOnly::FCompilationScope::GetLogForObject(Tree.Asset).Messages)
		{
			const FString MessageText = Message->ToText().ToString();
			NumFunctionCallMessages += MessageText.Contains(TEXT("Function call '")) ? 1 : 0;
			NumBindingMessages += MessageText.Contains(TEXT("Binding '")) ? 1 : 0;
		}

		// The reference inside the call must not be validated again as a standalone reference
		TestEqual(TEXT("The invalid call is reported once"), NumFunctionCallMessages, 1);
		TestEqual(TEXT("The call's reference is not reported as a binding"), NumBindingMessages, 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_FunctionCallArgumentsStopTheCompile, "Animation.AnimNext.Editor.AnimTree.Bindings.FunctionCallArguments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_FunctionCallArgumentsStopTheCompile::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraph* Graph = Tree.EditorData->GetGraph();
		if (!TestNotNull(TEXT("Editor data created a graph"), Graph))
		{
			return false;
		}

		const FAnimNextFunctionReference Function = FBindingFixture::AddFunctionWithInput(*Tree.EditorData, TEXT("GetSpeed"));
		if (!TestFalse(TEXT("The function was built"), Function.IsNone()))
		{
			return false;
		}

		// A call node made before its function had an input passes no arguments
		FUAFCallFunctionNodeDesc Desc;
		Desc.FunctionCall = FUAFFunctionCall(Function);
		UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, Desc);
		if (!TestNotNull(TEXT("The call node was added"), Node))
		{
			return false;
		}

		AddExpectedMessagePlain(TEXT("Function call '"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestEqual(TEXT("A call with no argument for an input is a compile error"), ValidateAndCountMessages(Tree, TEXT("Function call '"), EMessageSeverity::Error), 1);

		FUAFCallFunctionNodeDesc& StoredDesc = Node->NodeData.GetMutable<FUAFCallFunctionNodeDesc>();
		TestTrue(TEXT("Regenerating adds the missing argument"), UE::UAF::UncookedOnly::BindingPropertyUtils::RegenerateFunctionArguments(StoredDesc.FunctionCall));
		TestEqual(TEXT("A call with an argument for each input compiles"), ValidateAndCountMessages(Tree, TEXT("Function call '"), EMessageSeverity::Error), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_FunctionBindingArgumentsStopTheCompile, "Animation.AnimNext.Editor.AnimTree.Bindings.FunctionBindingArguments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_FunctionBindingArgumentsStopTheCompile::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraph* Graph = Tree.EditorData->GetGraph();
		if (!TestNotNull(TEXT("Editor data created a graph"), Graph))
		{
			return false;
		}

		const FAnimNextFunctionReference Function = FBindingFixture::AddFunctionWithInput(*Tree.EditorData, TEXT("GetSpeed"));
		if (!TestFalse(TEXT("The function was built"), Function.IsNone()))
		{
			return false;
		}

		// A binding made before its function had an input passes no arguments
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Function;
		Binding.FunctionCall = FUAFFunctionCall(Function);
		FUAFScalePlayRateNodeDesc Desc;
		Desc.PlayRateMultiplier.SetBinding(Binding);
		UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, Desc);
		if (!TestNotNull(TEXT("The play rate node was added"), Node))
		{
			return false;
		}

		AddExpectedMessagePlain(TEXT("Binding '"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
		TestEqual(TEXT("A binding with no argument for an input is a compile error"), ValidateAndCountMessages(Tree, TEXT("Binding '"), EMessageSeverity::Error), 1);

		FBindableFloat& StoredPlayRate = Node->NodeData.GetMutable<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier;
		const FUAFPropertyBinding* StoredBinding = StoredPlayRate.GetBinding();
		if (!TestNotNull(TEXT("The node keeps its binding"), StoredBinding))
		{
			return false;
		}
		FUAFPropertyBinding RegeneratedBinding = *StoredBinding;
		TestTrue(TEXT("Regenerating adds the missing argument"), UE::UAF::UncookedOnly::BindingPropertyUtils::RegenerateFunctionArguments(RegeneratedBinding.FunctionCall));
		StoredPlayRate.SetBinding(MoveTemp(RegeneratedBinding));
		TestEqual(TEXT("A binding with an argument for each input compiles"), ValidateAndCountMessages(Tree, TEXT("Binding '"), EMessageSeverity::Error), 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_BakedDescIsReportedWithoutAGraph, "Animation.AnimNext.Editor.AnimTree.Bindings.NoGraph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_BakedDescIsReportedWithoutAGraph::RunTest(const FString& InParameters)
	{
		// An asset predating the graph editor keeps its authored data in the baked NodeDesc until it is migrated
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ false, TEXT("Speed"));
		TestNull(TEXT("No graph was created"), Tree.EditorData->GetGraph());

		Tree.Asset->NodeDesc = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(MakeBoundScalePlayRateDesc(TEXT("Speed"), Tree.Asset)),
			{});

		const TArray<FReportedBinding> Reported = CollectPropertyBindings(Tree.AsBase());
		if (!TestEqual(TEXT("The bound multiplier is reported once"), Reported.Num(), 1))
		{
			return false;
		}

		TestEqual(TEXT("The site's owning object is the asset"), Reported[0].OwningObject, static_cast<const UObject*>(Tree.Asset));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_MutateWritesToTheAssetWithoutAGraph, "Animation.AnimNext.Editor.AnimTree.Bindings.MutateNoGraph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_MutateWritesToTheAssetWithoutAGraph::RunTest(const FString& InParameters)
	{
		// A site the no-graph walk reports has to be writable too. Reporting a binding a rename cannot
		// update would leave a never-migrated asset pointing at the old variable.
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ false, TEXT("Speed"));
		Tree.EditorData->AddVariable(TEXT("Renamed"), FAnimNextParamType::GetType<float>(), TEXT(""),
			/*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);

		Tree.Asset->NodeDesc = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFScalePlayRateNodeDesc>(MakeBoundScalePlayRateDesc(TEXT("Speed"), Tree.Asset)),
			{});

		TArray<UE::UAF::UncookedOnly::FUAFBindingSite> Sites;
		FBindingFixture::ForEachPropertyBinding(Tree.AsBase(),
			[&Sites](const FUAFPropertyBinding& InBinding, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
			{
				Sites.Add(InSite);
			});

		if (!TestEqual(TEXT("One binding site was found"), Sites.Num(), 1))
		{
			return false;
		}

		const bool bHandled = FBindingFixture::MutateBindableAtSite(Tree.AsBase(), Sites[0],
			[&Tree](FBindableValueBase* InBindable)
			{
				FUAFPropertyBinding NewBinding;
				NewBinding.SourceType = EUAFBindingSourceType::Variable;
				NewBinding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("Renamed"), Tree.Asset);
				InBindable->SetBinding(MoveTemp(NewBinding));
			});

		if (!TestTrue(TEXT("The mutation was handled"), bHandled))
		{
			return false;
		}

		// The authored half took the write
		const FUAFPropertyBinding* AuthoredBinding =
			Tree.Asset->NodeDesc.GetBase().Get<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier.GetBinding();
		if (!TestNotNull(TEXT("The authored multiplier has a binding"), AuthoredBinding))
		{
			return false;
		}
		TestEqual(TEXT("The authored binding names the new variable"), AuthoredBinding->SourceVariable.GetName(), FName(TEXT("Renamed")));

		// The baked half is what the runtime reads, so it has to be rebuilt from the authored one
		const FUAFPropertyBinding* BakedBinding =
			Tree.Asset->NodeDesc.Get().Get<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier.GetBinding();
		if (!TestNotNull(TEXT("The baked multiplier has a binding"), BakedBinding))
		{
			return false;
		}
		TestEqual(TEXT("The baked binding names the new variable"), BakedBinding->SourceVariable.GetName(), FName(TEXT("Renamed")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_MutateWritesToTheGraphNode, "Animation.AnimNext.Editor.AnimTree.Bindings.Mutate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_MutateWritesToTheGraphNode::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraph* Graph = Tree.EditorData->GetGraph();
		if (!TestNotNull(TEXT("Editor data created a graph"), Graph))
		{
			return false;
		}

		// The rename target has to exist as well, or the replacement reference cannot be built
		Tree.EditorData->AddVariable(TEXT("Renamed"), FAnimNextParamType::GetType<float>(), TEXT(""),
			/*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);

		UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, MakeBoundScalePlayRateDesc(TEXT("Speed"), Tree.Asset));

		// Connect the node to the output, so the rebake the mutation triggers produces a real descriptor
		UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph->FindOutputNode();
		if (!TestNotNull(TEXT("The graph has an output node"), OutputNode))
		{
			return false;
		}
		OutputNode->GetInputPin()->MakeLinkTo(Node->GetOutputPin());

		// Reproduce what a variable rename does: find the site, then write the new reference through it
		TArray<UE::UAF::UncookedOnly::FUAFBindingSite> Sites;
		FBindingFixture::ForEachPropertyBinding(Tree.AsBase(),
			[&Sites](const FUAFPropertyBinding& InBinding, const UE::UAF::UncookedOnly::FUAFBindingSite& InSite)
			{
				Sites.Add(InSite);
			});

		if (!TestEqual(TEXT("One binding site was found"), Sites.Num(), 1))
		{
			return false;
		}

		const bool bHandled = FBindingFixture::MutateBindableAtSite(Tree.AsBase(), Sites[0],
			[&Tree](FBindableValueBase* InBindable)
			{
				FUAFPropertyBinding NewBinding;
				NewBinding.SourceType = EUAFBindingSourceType::Variable;
				NewBinding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("Renamed"), Tree.Asset);
				InBindable->SetBinding(MoveTemp(NewBinding));
			});

		TestTrue(TEXT("The mutation was handled"), bHandled);

		// The write must land on the graph node's desc, which is the data the next bake reads
		const FUAFScalePlayRateNodeDesc& Desc = Node->NodeData.Get<FUAFScalePlayRateNodeDesc>();
		const FUAFPropertyBinding* Binding = Desc.PlayRateMultiplier.GetBinding();
		if (!TestNotNull(TEXT("The multiplier still has a binding"), Binding))
		{
			return false;
		}

		TestEqual(TEXT("The binding names the new variable"), Binding->SourceVariable.GetName(), FName(TEXT("Renamed")));

		// The mutation marks the graph stale, which auto-recompile turns into a rebake. Without that the
		// runtime would keep reading a baked descriptor that still names the old variable.
		const TInstancedStruct<FUAFAnimNodeDesc>& BakedDesc = Tree.Asset->NodeDesc.Get();
		if (!TestTrue(TEXT("The asset re-baked its descriptor"), BakedDesc.IsValid()))
		{
			return false;
		}

		const FUAFPropertyBinding* BakedBinding = BakedDesc.Get<FUAFScalePlayRateNodeDesc>().PlayRateMultiplier.GetBinding();
		if (!TestNotNull(TEXT("The baked multiplier has a binding"), BakedBinding))
		{
			return false;
		}

		TestEqual(TEXT("The baked binding names the new variable"), BakedBinding->SourceVariable.GetName(), FName(TEXT("Renamed")));

		return true;
	}

	namespace
	{
		FUAFAnimTreeOutputTestNodeDesc MakeWriteDesc(FName InVariableName, const UObject* InVariableOwner)
		{
			FUAFAnimTreeOutputTestNodeDesc Desc;
			FUAFOutputPropertyBinding Binding;
			Binding.TargetVariable = FAnimNextVariableReference::FromName(InVariableName, InVariableOwner);
			Desc.Speed.SetBinding(Binding);
			return Desc;
		}

		void ReplaceVariable(FTestAnimTreeWithEditorData& InTree, FName InFind, FName InReplace)
		{
			const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(InFind, FSoftObjectPath(InTree.Asset));
			const FAnimNextSoftVariableReference Replace = InReplace.IsNone()
				? FAnimNextSoftVariableReference()
				: FAnimNextSoftVariableReference::FromName(InReplace, FSoftObjectPath(InTree.Asset));
			UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(InTree.EditorData, Find, Replace, false, false, false);
		}

		FName WriteTarget(const TInstancedStruct<FUAFAnimNodeDesc>& InDesc)
		{
			const FUAFAnimTreeOutputTestNodeDesc* Desc = InDesc.GetPtr<FUAFAnimTreeOutputTestNodeDesc>();
			const FUAFOutputPropertyBinding* Binding = Desc ? Desc->Speed.GetBinding() : nullptr;
			return Binding ? Binding->TargetVariable.GetName() : NAME_None;
		}

		// Adds a node writing InVariable and links it to the output so the tree bakes.
		UUAFAnimTreeEdGraphNode* AddConnectedWriteNode(FTestAnimTreeWithEditorData& InTree, FName InVariable)
		{
			UUAFAnimTreeEdGraph* Graph = InTree.EditorData->GetGraph();
			UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph ? Graph->FindOutputNode() : nullptr;
			if (OutputNode == nullptr)
			{
				return nullptr;
			}
			UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, MakeWriteDesc(InVariable, InTree.Asset));
			OutputNode->GetInputPin()->MakeLinkTo(Node->GetOutputPin());
			return Node;
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_ReplaceRetargetsGraphNodeWrites, "Animation.AnimNext.Editor.AnimTree.Bindings.OutputReplace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_ReplaceRetargetsGraphNodeWrites::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		Tree.EditorData->AddVariable(TEXT("Renamed"), FAnimNextParamType::GetType<float>(), TEXT(""),
			/*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);
		UUAFAnimTreeEdGraphNode* Node = AddConnectedWriteNode(Tree, TEXT("Speed"));
		if (!TestNotNull(TEXT("The write node was added"), Node))
		{
			return false;
		}

		ReplaceVariable(Tree, TEXT("Speed"), TEXT("Renamed"));

		TestEqual(TEXT("The graph node writes the new variable"), WriteTarget(Node->NodeData), FName(TEXT("Renamed")));
		TestEqual(TEXT("The baked node writes the new variable"), WriteTarget(Tree.Asset->NodeDesc.Get()), FName(TEXT("Renamed")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_ReplaceWithNoneClearsGraphNodeWrites, "Animation.AnimNext.Editor.AnimTree.Bindings.OutputReplaceNone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_ReplaceWithNoneClearsGraphNodeWrites::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ true, TEXT("Speed"));
		UUAFAnimTreeEdGraphNode* Node = AddConnectedWriteNode(Tree, TEXT("Speed"));
		if (!TestNotNull(TEXT("The write node was added"), Node))
		{
			return false;
		}

		ReplaceVariable(Tree, TEXT("Speed"), NAME_None);

		TestEqual(TEXT("The graph node write is cleared"), WriteTarget(Node->NodeData), NAME_None);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeBinding_ReplaceRetargetsUnmigratedWrites, "Animation.AnimNext.Editor.AnimTree.Bindings.OutputReplaceNoGraph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeBinding_ReplaceRetargetsUnmigratedWrites::RunTest(const FString& InParameters)
	{
		FTestAnimTreeWithEditorData Tree(/*bCreateGraph*/ false, TEXT("Speed"));
		Tree.EditorData->AddVariable(TEXT("Renamed"), FAnimNextParamType::GetType<float>(), TEXT(""),
			/*bSetupUndoRedo*/ false, /*bPrintPythonCommand*/ false);
		Tree.Asset->NodeDesc = FUAFAnimNodeDescEx::Make(
			TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFAnimTreeOutputTestNodeDesc>(MakeWriteDesc(TEXT("Speed"), Tree.Asset)),
			{});

		ReplaceVariable(Tree, TEXT("Speed"), TEXT("Renamed"));

		TestEqual(TEXT("The authored node writes the new variable"), WriteTarget(Tree.Asset->NodeDesc.GetBase()), FName(TEXT("Renamed")));
		TestEqual(TEXT("The baked node writes the new variable"), WriteTarget(Tree.Asset->NodeDesc.Get()), FName(TEXT("Renamed")));
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
