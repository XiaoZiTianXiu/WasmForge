// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieGraphEditorTestUtilities.h"

#include "Editor.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/World.h"
#include "Graph/MovieEdGraph.h"
#include "Graph/MovieEdGraphNode.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphEditorDataSource.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphSchema.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Graph/Nodes/MovieGraphBooleanNodes.h"
#include "Graph/Nodes/MovieGraphBranchNode.h"
#include "Graph/Nodes/MovieGraphComparisonNodes.h"
#include "Graph/Nodes/MovieGraphDeferredPassNode.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphInputNode.h"
#include "Graph/Nodes/MovieGraphOperatorNode.h"
#include "Graph/Nodes/MovieGraphOutputNode.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"
#include "Graph/Nodes/MovieGraphRenderLayerNode.h"
#include "Graph/Nodes/MovieGraphSamplingMethodNode.h"
#include "Graph/Nodes/MovieGraphSelectNode.h"
#include "Graph/Nodes/MovieGraphStringNodes.h"
#include "Graph/Nodes/MovieGraphSubgraphNode.h"
#include "Graph/Nodes/MovieGraphVariableNode.h"
#include "Graph/Nodes/MovieGraphWarmUpSettingNode.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "LevelSequence.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieJobVariableAssignmentContainer.h"
#include "MovieGraphImageSequenceOutputNode.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineDataTypes.h"
#include "ScopedTransaction.h"
#include "Templates/Function.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

namespace UE::MovieGraph::Private::Tests::Operators
{
namespace
{
constexpr EAutomationTestFlags OperatorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

const FName ConditionPinName("Condition");

/** Resolves the operator's Result pin directly. Unset if the result can't be resolved. */
TOptional<bool> ResolveBoolResult(const UMovieGraphOperatorNode* InNode)
{
	const FMovieGraphEvaluationContext Context;
	FString Value;
	bool bValue = false;
	if (InNode && InNode->ResolveValueForOutputPin(UMovieGraphOperatorNode::ResultPinName, Context, Value) && UMovieGraphOperatorNode::ParseBool(Value, bValue))
	{
		return bValue;
	}

	return {};
}

FString BoolsToString(TConstArrayView<bool> InValues)
{
	TArray<FString> Strings;
	for (const bool bValue : InValues)
	{
		Strings.Add(LexToString(bValue));
	}
	return FString::Join(Strings, TEXT(", "));
}

TArray<FString> GetInputPinLabels(const UMovieGraphNode* InNode)
{
	TArray<FString> Labels;
	for (const UMovieGraphPin* Pin : InNode->GetInputPins())
	{
		Labels.Add(Pin->Properties.Label.ToString());
	}
	return Labels;
}

/** Checks InNode's result (with literal operands) for every combination of Bool inputs. */
void TestTruthTable(FAutomationTestBase& InTest, UMovieGraphOperatorNode* InNode, const FString& InName, TFunctionRef<bool(TConstArrayView<bool>)> InExpected)
{
	const int32 NumOperands = InNode->GetNumOperands();
	for (uint32 Bits = 0; Bits < (1u << NumOperands); ++Bits)
	{
		TArray<bool> Values;
		for (int32 Index = 0; Index < NumOperands; ++Index)
		{
			Values.Add(((Bits >> Index) & 1) != 0);
			InNode->SetOperandValue(Index, LexToString(Values.Last()));
		}

		const FString What = FString::Printf(TEXT("%s(%s)"), *InName, *BoolsToString(Values));
		const TOptional<bool> Result = ResolveBoolResult(InNode);
		if (InTest.TestTrue(FString::Printf(TEXT("%s resolves"), *What), Result.IsSet()))
		{
			InTest.TestEqual(What, Result.GetValue(), InExpected(Values));
		}
	}
}

UMovieGraphVariable* AddVariable(UMovieGraphConfig* InGraph, const FName InName, const EMovieGraphValueType InValueType, const FString& InDefaultValue, UObject* InValueTypeObject = nullptr)
{
	UMovieGraphVariable* Variable = InGraph->AddVariable(InName);
	if (Variable)
	{
		Variable->SetValueType(InValueType, InValueTypeObject);
		if (!InDefaultValue.IsEmpty())
		{
			Variable->SetValueSerializedString(InDefaultValue);
		}
	}
	return Variable;
}

/** Creates a node for InVariable and connects it to InPinName on InNode. Returns the variable node. */
UMovieGraphVariableNode* ConnectVariable(UMovieGraphConfig* InGraph, UMovieGraphVariable* InVariable, UMovieGraphNode* InNode, const FName InPinName)
{
	UMovieGraphVariableNode* VariableNode = InGraph->ConstructRuntimeNode<UMovieGraphVariableNode>();
	VariableNode->SetVariable(InVariable);
	InGraph->AddLabeledEdge(VariableNode, FName(InVariable->GetMemberName()), InNode, InPinName);
	return VariableNode;
}

bool IsConnectedTo(const UMovieGraphNode* InNode, const FName InInputPinName, const UMovieGraphNode* InUpstreamNode)
{
	const UMovieGraphPin* Pin = InNode->GetInputPin(InInputPinName, EMovieGraphPinQueryRequirement::BuiltIn);
	const UMovieGraphPin* ConnectedPin = Pin ? Pin->GetFirstConnectedPin() : nullptr;
	return ConnectedPin && (ConnectedPin->Node == InUpstreamNode);
}

enum class EFollowedBranch : uint8
{
	True,
	False,
	Neither
};

const TCHAR* GetBranchName(const EFollowedBranch InBranch)
{
	switch (InBranch)
	{
	case EFollowedBranch::True:		return TEXT("True");
	case EFollowedBranch::False:	return TEXT("False");
	default:						return TEXT("Neither");
	}
}

/**
 * A graph whose Globals branch goes through a node that chooses between two branches (a Branch node by default). The "true" branch has a
 * Deferred Renderer node and the "false" branch has a Path Tracer node, so the flattened graph shows which one was followed.
 */
struct FBranchFixture
{
	UMovieGraphConfig* Graph = nullptr;
	UMovieGraphBranchNode* Branch = nullptr;

	bool IsValid() const
	{
		return Graph && Branch;
	}

	FMovieGraphTraversalContext MakeContext() const
	{
		FMovieGraphTraversalContext Context;
		Context.RootGraph = Graph;
		return Context;
	}
};

FBranchFixture MakeBranchFixture(const FName InGraphName)
{
	FBranchFixture Fixture;
	Fixture.Graph = CreateNewMovieGraphConfig(InGraphName);
	if (!Fixture.Graph)
	{
		return Fixture;
	}

	Fixture.Branch = Fixture.Graph->ConstructRuntimeNode<UMovieGraphBranchNode>();
	UMovieGraphDeferredRenderPassNode* TrueNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphPathTracerRenderPassNode* FalseNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphPathTracerRenderPassNode>();
	if (!Fixture.Branch || !TrueNode || !FalseNode)
	{
		Fixture.Branch = nullptr;
		return Fixture;
	}

	Fixture.Graph->AddLabeledEdge(Fixture.Branch, NAME_None, Fixture.Graph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);
	Fixture.Graph->AddLabeledEdge(TrueNode, NAME_None, Fixture.Branch, "True");
	Fixture.Graph->AddLabeledEdge(FalseNode, NAME_None, Fixture.Branch, "False");
	return Fixture;
}

UMovieGraphEvaluatedConfig* Flatten(FAutomationTestBase& InTest, UMovieGraphConfig* InGraph, const FMovieGraphTraversalContext& InContext)
{
	FString FlattenError;
	UMovieGraphEvaluatedConfig* EvaluatedConfig = InGraph->CreateFlattenedGraph(InContext, FlattenError);
	if (!EvaluatedConfig)
	{
		InTest.AddError(FString::Printf(TEXT("Unable to flatten the graph: %s"), *FlattenError));
	}
	return EvaluatedConfig;
}

EFollowedBranch GetFollowedBranch(FAutomationTestBase& InTest, UMovieGraphConfig* InGraph, const FMovieGraphTraversalContext& InContext)
{
	const UMovieGraphEvaluatedConfig* EvaluatedConfig = Flatten(InTest, InGraph, InContext);
	if (!EvaluatedConfig)
	{
		return EFollowedBranch::Neither;
	}

	constexpr bool bIncludeCDOs = false;
	constexpr bool bExactMatch = true;
	const bool bFollowedTrue = EvaluatedConfig->GetSettingForBranch(UMovieGraphDeferredRenderPassNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch) != nullptr;
	const bool bFollowedFalse = EvaluatedConfig->GetSettingForBranch(UMovieGraphPathTracerRenderPassNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch) != nullptr;
	if (bFollowedTrue && bFollowedFalse)
	{
		InTest.AddError(TEXT("Both branches were followed."));
	}

	return bFollowedTrue ? EFollowedBranch::True : (bFollowedFalse ? EFollowedBranch::False : EFollowedBranch::Neither);
}

void TestFollowedBranch(FAutomationTestBase& InTest, const FString& InWhat, UMovieGraphConfig* InGraph, const FMovieGraphTraversalContext& InContext, const EFollowedBranch InExpected)
{
	const EFollowedBranch Followed = GetFollowedBranch(InTest, InGraph, InContext);
	InTest.TestEqual(FString::Printf(TEXT("%s: followed branch"), *InWhat), FString(GetBranchName(Followed)), FString(GetBranchName(InExpected)));
}

void SetBoolVariables(TConstArrayView<UMovieGraphVariable*> InVariables, TConstArrayView<bool> InValues)
{
	for (int32 Index = 0; Index < InVariables.Num(); ++Index)
	{
		InVariables[Index]->SetValueBool(InValues[Index]);
	}
}

UMovieGraphVariable* FindGlobalVariable(UMovieGraphConfig* InGraph, const FString& InName)
{
	constexpr bool bIncludeGlobal = true;
	for (UMovieGraphVariable* Variable : InGraph->GetVariables(bIncludeGlobal))
	{
		if (Variable && Variable->IsGlobal() && (Variable->GetMemberName() == InName))
		{
			return Variable;
		}
	}
	return nullptr;
}
}

/**
 * 1) Set every combination of literal (unconnected) inputs on AND and OR (with 2 and 3 inputs), NOT, and XOR
 * 2) Verify the Result pin resolves to the expected value each time
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorBooleanTruthTableTest, "VirtualProduction.MovieGraph.Operators.BooleanTruthTables", OperatorTestFlags);
bool FMovieGraphOperatorBooleanTruthTableTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorBooleanTruthTableTest");
	UMovieGraphAndNode* AndNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphAndNode>() : nullptr;
	UMovieGraphOrNode* OrNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphOrNode>() : nullptr;
	UMovieGraphNotNode* NotNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphNotNode>() : nullptr;
	UMovieGraphXorNode* XorNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphXorNode>() : nullptr;
	if (!AndNode || !OrNode || !NotNode || !XorNode)
	{
		AddError(TEXT("Unable to create the graph or the boolean nodes."));
		return false;
	}

	TestEqual(TEXT("AND starts with 2 inputs"), AndNode->GetNumOperands(), 2);
	TestEqual(TEXT("OR starts with 2 inputs"), OrNode->GetNumOperands(), 2);
	TestEqual(TEXT("NOT has 1 input"), NotNode->GetNumOperands(), 1);
	TestEqual(TEXT("XOR has 2 inputs"), XorNode->GetNumOperands(), 2);
	TestTrue(TEXT("AND's pins"), GetInputPinLabels(AndNode) == TArray<FString>{ TEXT("A"), TEXT("B") });
	TestTrue(TEXT("NOT's pin"), GetInputPinLabels(NotNode) == TArray<FString>{ TEXT("A") });
	const UMovieGraphPin* AndResultPin = AndNode->GetOutputPin(UMovieGraphOperatorNode::ResultPinName);
	const UMovieGraphPin* AndFirstInputPin = AndNode->GetInputPin("A");
	if (!TestNotNull(TEXT("AND has a Result pin"), AndResultPin) || !TestNotNull(TEXT("AND has an A pin"), AndFirstInputPin))
	{
		return false;
	}
	check(AndResultPin && AndFirstInputPin);
	TestEqual(TEXT("The Result pin is a Bool"), AndResultPin->Properties.Type, EMovieGraphValueType::Bool);
	TestEqual(TEXT("The inputs are Bools"), AndFirstInputPin->Properties.Type, EMovieGraphValueType::Bool);
	TestEqual(TEXT("New inputs are false"), AndNode->GetOperandValue(0), FString(TEXT("false")));

	auto All = [](TConstArrayView<bool> InValues) { return !InValues.Contains(false); };
	auto Any = [](TConstArrayView<bool> InValues) { return InValues.Contains(true); };

	TestTruthTable(*this, AndNode, TEXT("AND"), All);
	TestTruthTable(*this, OrNode, TEXT("OR"), Any);
	TestTruthTable(*this, NotNode, TEXT("NOT"), [](TConstArrayView<bool> InValues) { return !InValues[0]; });
	TestTruthTable(*this, XorNode, TEXT("XOR"), [](TConstArrayView<bool> InValues) { return InValues[0] != InValues[1]; });

	AndNode->SetNumOperands(3);
	OrNode->SetNumOperands(3);
	TestTruthTable(*this, AndNode, TEXT("AND"), All);
	TestTruthTable(*this, OrNode, TEXT("OR"), Any);

	return true;
}

/**
 * 1) Connect Bool variables to AND (3 inputs), OR (3 inputs), XOR, and NOT, and connect the node's Result to a Branch node's Condition
 * 2) Flatten the graph for every combination of variable values
 * 3) Verify the branch matching the operator's result is followed, and that an unconnected input uses its literal value
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorBooleanBranchTest, "VirtualProduction.MovieGraph.Operators.BooleanThroughBranch", OperatorTestFlags);
bool FMovieGraphOperatorBooleanBranchTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	struct FCase
	{
		TSubclassOf<UMovieGraphOperatorNode> NodeClass;
		int32 NumOperands;
		TFunction<bool(TConstArrayView<bool>)> Expected;
	};

	const TArray<FCase> Cases = {
		{ UMovieGraphAndNode::StaticClass(), 3, [](TConstArrayView<bool> InValues) { return !InValues.Contains(false); } },
		{ UMovieGraphOrNode::StaticClass(), 3, [](TConstArrayView<bool> InValues) { return InValues.Contains(true); } },
		{ UMovieGraphXorNode::StaticClass(), 2, [](TConstArrayView<bool> InValues) { return InValues[0] != InValues[1]; } },
		{ UMovieGraphNotNode::StaticClass(), 1, [](TConstArrayView<bool> InValues) { return !InValues[0]; } },
	};

	for (const FCase& Case : Cases)
	{
		const FBranchFixture Fixture = MakeBranchFixture(*FString::Printf(TEXT("OperatorBooleanBranchTest_%s"), *Case.NodeClass->GetName()));
		UMovieGraphOperatorNode* OperatorNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphOperatorNode>(Case.NodeClass) : nullptr;
		if (!OperatorNode)
		{
			AddError(FString::Printf(TEXT("Unable to create the graph or a %s node."), *Case.NodeClass->GetName()));
			return false;
		}

		OperatorNode->SetNumOperands(Case.NumOperands);
		Fixture.Graph->AddLabeledEdge(OperatorNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);

		TArray<UMovieGraphVariable*> Variables;
		for (int32 Index = 0; Index < Case.NumOperands; ++Index)
		{
			Variables.Add(AddVariable(Fixture.Graph, *FString::Printf(TEXT("Var%d"), Index), EMovieGraphValueType::Bool, TEXT("false")));
			ConnectVariable(Fixture.Graph, Variables.Last(), OperatorNode, OperatorNode->GetOperandPinName(Index));
		}

		for (uint32 Bits = 0; Bits < (1u << Case.NumOperands); ++Bits)
		{
			TArray<bool> Values;
			for (int32 Index = 0; Index < Case.NumOperands; ++Index)
			{
				Values.Add(((Bits >> Index) & 1) != 0);
			}
			SetBoolVariables(Variables, Values);

			TestFollowedBranch(*this, FString::Printf(TEXT("%s(%s)"), *Case.NodeClass->GetName(), *BoolsToString(Values)), Fixture.Graph, Fixture.MakeContext(),
				Case.Expected(Values) ? EFollowedBranch::True : EFollowedBranch::False);
		}
	}

	// One connected input and one literal input
	const FBranchFixture Fixture = MakeBranchFixture("OperatorBooleanBranchTest_Mixed");
	UMovieGraphAndNode* AndNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphAndNode>() : nullptr;
	UMovieGraphVariable* Variable = AndNode ? AddVariable(Fixture.Graph, "Flag", EMovieGraphValueType::Bool, TEXT("true")) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the mixed graph."));
		return false;
	}

	Fixture.Graph->AddLabeledEdge(AndNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);
	ConnectVariable(Fixture.Graph, Variable, AndNode, "A");
	AndNode->SetOperandValue(0, TEXT("false"));
	AndNode->SetOperandValue(1, TEXT("true"));
	TestFollowedBranch(*this, TEXT("Connected true AND literal true (the literal value of the connected input is ignored)"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	AndNode->SetOperandValue(1, TEXT("false"));
	TestFollowedBranch(*this, TEXT("Connected true AND literal false"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::False);

	return true;
}

/**
 * 1) Add and remove inputs on AND with SetNumOperands(), AddOperand(), and RemoveOperand(), including removing a connected input in the middle
 * 2) Verify the pins, values, and connections follow, that invalid requests change nothing, and that undo/redo restores the inputs
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorVariadicInputsTest, "VirtualProduction.MovieGraph.Operators.VariadicInputs", OperatorTestFlags);
bool FMovieGraphOperatorVariadicInputsTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphConfig* Graph = NewObject<UMovieGraphConfig>(GetTransientPackage(), NAME_None, RF_Transactional);
	UMovieGraphAndNode* AndNode = Graph->ConstructRuntimeNode<UMovieGraphAndNode>();
	UMovieGraphNotNode* NotNode = Graph->ConstructRuntimeNode<UMovieGraphNotNode>();
	UMovieGraphXorNode* XorNode = Graph->ConstructRuntimeNode<UMovieGraphXorNode>();
	if (!AndNode || !NotNode || !XorNode)
	{
		AddError(TEXT("Unable to create the nodes."));
		return false;
	}

	TestTrue(TEXT("AND takes a variable number of inputs"), AndNode->HasVariableNumOperands());
	TestFalse(TEXT("NOT takes a fixed number of inputs"), NotNode->HasVariableNumOperands());
	TestFalse(TEXT("XOR takes a fixed number of inputs"), XorNode->HasVariableNumOperands());
	TestEqual(TEXT("AND takes at least 2 inputs"), AndNode->GetMinNumOperands(), 2);
	TestEqual(TEXT("AND takes up to 26 inputs"), AndNode->GetMaxNumOperands(), 26);

	// Add inputs and connect a variable to each
	AndNode->SetNumOperands(4);
	TestTrue(TEXT("SetNumOperands(4) adds pins C and D"), GetInputPinLabels(AndNode) == TArray<FString>{ TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") });

	TArray<UMovieGraphVariableNode*> VariableNodes;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		UMovieGraphVariable* Variable = AddVariable(Graph, *FString::Printf(TEXT("Var%d"), Index), EMovieGraphValueType::Bool, TEXT("true"));
		VariableNodes.Add(ConnectVariable(Graph, Variable, AndNode, AndNode->GetOperandPinName(Index)));
	}
	AndNode->SetOperandValue(2, TEXT("true"));
	AndNode->SetOperandValue(3, TEXT("false"));

	UMoviePipelineEdGraph::GetOrCreateEditorGraph(Graph);
	auto TestEditorInputs = [this, AndNode, &VariableNodes](TConstArrayView<int32> InSourceIndices)
	{
		const UMoviePipelineEdGraphNodeBase* EditorNode = Cast<UMoviePipelineEdGraphNodeBase>(AndNode->GraphNode);
		if (!TestNotNull(TEXT("AND has an editor node"), EditorNode))
		{
			return;
		}
		check(EditorNode);

		for (int32 Index = 0; Index < InSourceIndices.Num(); ++Index)
		{
			const UEdGraphPin* Pin = EditorNode->FindPin(AndNode->GetOperandPinName(Index), EGPD_Input);
			if (TestNotNull(TEXT("The operand has an editor pin"), Pin))
			{
				check(Pin);
				TestEqual(TEXT("Each editor input has exactly one connection"), Pin->LinkedTo.Num(), 1);
				if (Pin->LinkedTo.Num() == 1)
				{
					TestTrue(TEXT("The editor connection matches the runtime operand"),
						Pin->LinkedTo[0]->GetOwningNode() == VariableNodes[InSourceIndices[Index]]->GraphNode);
				}
			}
		}
	};
	TestEditorInputs(TArray<int32>{ 0, 1, 2, 3 });

	// Remove B: C and D move up, with their values and connections
	int32 NumNodeChangedBroadcasts = 0;
	const FDelegateHandle NodeChangedHandle = AndNode->OnNodeChangedDelegate.AddLambda([&NumNodeChangedBroadcasts](const UMovieGraphNode*) { ++NumNodeChangedBroadcasts; });
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Remove Input")));
		AndNode->RemoveOperand(1);
	}
	AndNode->OnNodeChangedDelegate.Remove(NodeChangedHandle);

	TestTrue(TEXT("Removing an input notifies the graph editor"), NumNodeChangedBroadcasts > 0);
	TestTrue(TEXT("Removing B leaves pins A, B, and C"), GetInputPinLabels(AndNode) == TArray<FString>{ TEXT("A"), TEXT("B"), TEXT("C") });
	TestTrue(TEXT("A keeps its connection"), IsConnectedTo(AndNode, "A", VariableNodes[0]));
	TestTrue(TEXT("The old C is now B, with its connection"), IsConnectedTo(AndNode, "B", VariableNodes[2]));
	TestTrue(TEXT("The old D is now C, with its connection"), IsConnectedTo(AndNode, "C", VariableNodes[3]));
	TestFalse(TEXT("The removed input's connection is broken on the other side too"), VariableNodes[1]->GetOutputPins()[0]->IsConnected());
	TestEqual(TEXT("The old C's value moved to B"), AndNode->GetOperandValue(1), FString(TEXT("true")));
	TestEqual(TEXT("The old D's value moved to C"), AndNode->GetOperandValue(2), FString(TEXT("false")));
	TestEditorInputs(TArray<int32>{ 0, 2, 3 });
	const UMoviePipelineEdGraphNodeBase* RemovedVariableEditorNode = Cast<UMoviePipelineEdGraphNodeBase>(VariableNodes[1]->GraphNode);
	TestTrue(TEXT("The removed input's editor wire is gone"), RemovedVariableEditorNode && RemovedVariableEditorNode->Pins[0]->LinkedTo.IsEmpty());

	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores 4 inputs"), AndNode->GetNumOperands(), 4);
	TestTrue(TEXT("Undo restores the pins"), GetInputPinLabels(AndNode) == TArray<FString>{ TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") });
	TestTrue(TEXT("Undo restores B's connection"), IsConnectedTo(AndNode, "B", VariableNodes[1]));
	TestTrue(TEXT("Undo restores D's connection"), IsConnectedTo(AndNode, "D", VariableNodes[3]));
	TestEqual(TEXT("Undo restores D's value"), AndNode->GetOperandValue(3), FString(TEXT("false")));
	TestEditorInputs(TArray<int32>{ 0, 1, 2, 3 });

	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo removes the input again"), AndNode->GetNumOperands(), 3);
	TestTrue(TEXT("Redo moves the old C's connection to B"), IsConnectedTo(AndNode, "B", VariableNodes[2]));
	TestEditorInputs(TArray<int32>{ 0, 2, 3 });

	// Add an input in a transaction, then undo it
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Add Input")));
		AndNode->AddOperand();
	}
	TestEqual(TEXT("AddOperand adds an input"), AndNode->GetNumOperands(), 4);
	TestTrue(TEXT("The added input is D"), AndNode->GetOperandPinName(3) == FName("D"));
	TestEqual(TEXT("The added input is false"), AndNode->GetOperandValue(3), FString(TEXT("false")));
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the added input"), AndNode->GetNumOperands(), 3);
	TestTrue(TEXT("Undo removes the added pin"), GetInputPinLabels(AndNode) == TArray<FString>{ TEXT("A"), TEXT("B"), TEXT("C") });

	// Invalid requests change nothing
	const TArray<UMovieGraphPin*> PinsBefore = AndNode->GetInputPins();
	AndNode->SetNumOperands(1);
	AndNode->SetNumOperands(27);
	AndNode->RemoveOperand(3);
	AndNode->RemoveOperand(-1);
	TestTrue(TEXT("Invalid counts and indices leave the pins unchanged"), AndNode->GetInputPins() == PinsBefore);
	TestEqual(TEXT("Invalid counts and indices leave the inputs unchanged"), AndNode->GetNumOperands(), 3);

	AndNode->SetNumOperands(2);
	AndNode->RemoveOperand(0);
	TestEqual(TEXT("AND can't go below 2 inputs"), AndNode->GetNumOperands(), 2);

	AndNode->SetNumOperands(26);
	TestEqual(TEXT("AND can have 26 inputs"), AndNode->GetNumOperands(), 26);
	TestTrue(TEXT("The last input is Z"), AndNode->GetOperandPinName(25) == FName("Z"));
	AndNode->AddOperand();
	TestEqual(TEXT("AND can't go above 26 inputs"), AndNode->GetNumOperands(), 26);

	NotNode->SetNumOperands(2);
	NotNode->AddOperand();
	TestEqual(TEXT("NOT keeps 1 input"), NotNode->GetNumOperands(), 1);
	XorNode->RemoveOperand(0);
	TestEqual(TEXT("XOR keeps 2 inputs"), XorNode->GetNumOperands(), 2);

	return true;
}

/**
 * 1) Set literal inputs on the comparison nodes for each supported type
 * 2) Verify Equal, Not Equal, Less, Less Equal, Greater, and Greater Equal, including the error tolerance, case sensitivity, and enums
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorComparisonTypesTest, "VirtualProduction.MovieGraph.Operators.ComparisonTypes", OperatorTestFlags);
bool FMovieGraphOperatorComparisonTypesTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorComparisonTypesTest");
	TArray<UMovieGraphComparisonNode*> Nodes;
	for (UClass* NodeClass : { UMovieGraphEqualNode::StaticClass(), UMovieGraphNotEqualNode::StaticClass(), UMovieGraphLessNode::StaticClass(),
		UMovieGraphLessEqualNode::StaticClass(), UMovieGraphGreaterNode::StaticClass(), UMovieGraphGreaterEqualNode::StaticClass() })
	{
		Nodes.Add(Graph ? Graph->ConstructRuntimeNode<UMovieGraphComparisonNode>(NodeClass) : nullptr);
		if (!Nodes.Last())
		{
			AddError(TEXT("Unable to create the comparison nodes."));
			return false;
		}
	}

	UMovieGraphComparisonNode* EqualNode = Nodes[0];
	UMovieGraphComparisonNode* NotEqualNode = Nodes[1];
	TestEqual(TEXT("Equal starts with String inputs"), EqualNode->GetDataType(), EMovieGraphValueType::String);
	TestEqual(TEXT("Less starts with Int32 inputs"), Nodes[2]->GetDataType(), EMovieGraphValueType::Int32);
	TestTrue(TEXT("Comparison pins are A and B"), GetInputPinLabels(EqualNode) == TArray<FString>{ TEXT("A"), TEXT("B") });

	// Expected results, in the order of Nodes: ==, !=, <, <=, >, >=
	auto TestCompare = [this](UMovieGraphComparisonNode* InNode, const FString& InA, const FString& InB, const bool bInExpected)
	{
		InNode->SetOperandValue(0, InA);
		InNode->SetOperandValue(1, InB);
		const FString What = FString::Printf(TEXT("%s(%s) %s %s"), *StaticEnum<EMovieGraphValueType>()->GetNameStringByValue(static_cast<int64>(InNode->GetDataType())),
			*InNode->GetClass()->GetName(), *InA, *InB);
		const TOptional<bool> Result = ResolveBoolResult(InNode);
		if (TestTrue(FString::Printf(TEXT("%s resolves"), *What), Result.IsSet()))
		{
			TestEqual(What, Result.GetValue(), bInExpected);
		}
	};

	auto TestAllComparisons = [&Nodes, &TestCompare](const EMovieGraphValueType InType, const FString& InA, const FString& InB, const TArray<bool>& InExpected, UObject* InTypeObject = nullptr)
	{
		for (int32 Index = 0; Index < Nodes.Num(); ++Index)
		{
			Nodes[Index]->SetDataType(InType, InTypeObject);
			TestCompare(Nodes[Index], InA, InB, InExpected[Index]);
		}
	};

	const TArray<bool> LessResults = { false, true, true, true, false, false };
	const TArray<bool> EqualResults = { true, false, false, true, false, true };
	const TArray<bool> GreaterResults = { false, true, false, false, true, true };

	for (const EMovieGraphValueType IntegerType : { EMovieGraphValueType::Byte, EMovieGraphValueType::Int32, EMovieGraphValueType::Int64 })
	{
		TestAllComparisons(IntegerType, TEXT("3"), TEXT("5"), LessResults);
		TestAllComparisons(IntegerType, TEXT("5"), TEXT("5"), EqualResults);
		TestAllComparisons(IntegerType, TEXT("200"), TEXT("5"), GreaterResults);
	}

	TestAllComparisons(EMovieGraphValueType::Int32, TEXT("-7"), TEXT("2"), LessResults);
	TestAllComparisons(EMovieGraphValueType::Int64, TEXT("9000000001"), TEXT("9000000000"), GreaterResults);

	for (const EMovieGraphValueType FloatingPointType : { EMovieGraphValueType::Float, EMovieGraphValueType::Double })
	{
		TestAllComparisons(FloatingPointType, TEXT("1.25"), TEXT("1.5"), LessResults);
		TestAllComparisons(FloatingPointType, TEXT("-2.5"), TEXT("-2.5"), EqualResults);
		TestAllComparisons(FloatingPointType, TEXT("3"), TEXT("1e-3"), GreaterResults);

		// The tolerance applies to Equal and Not Equal only; the ordering nodes compare exactly
		EqualNode->ErrorTolerance = 0.5;
		NotEqualNode->ErrorTolerance = 0.5;
		Nodes[3]->ErrorTolerance = 0.5;
		TestCompare(EqualNode, TEXT("1"), TEXT("1.25"), true);
		TestCompare(NotEqualNode, TEXT("1"), TEXT("1.25"), false);
		TestCompare(Nodes[3], TEXT("1.25"), TEXT("1"), false);
		EqualNode->ErrorTolerance = 0.1;
		NotEqualNode->ErrorTolerance = 0.1;
		TestCompare(EqualNode, TEXT("1"), TEXT("1.25"), false);
		TestCompare(NotEqualNode, TEXT("1"), TEXT("1.25"), true);
		EqualNode->ErrorTolerance = 0.0;
		TestCompare(EqualNode, TEXT("1.5"), TEXT("1.5"), true);
	}

	// Equality-only types
	for (const EMovieGraphValueType EqualityType : { EMovieGraphValueType::Bool, EMovieGraphValueType::Name, EMovieGraphValueType::String,
		EMovieGraphValueType::Text, EMovieGraphValueType::Enum })
	{
		UObject* TypeObject = (EqualityType == EMovieGraphValueType::Enum) ? StaticEnum<EMovieGraphBranchRestriction>() : nullptr;
		for (UMovieGraphComparisonNode* Node : Nodes)
		{
			Node->SetDataType(EqualityType, TypeObject);
			const bool bIsEquality = (Node == EqualNode) || (Node == NotEqualNode);
			TestEqual(FString::Printf(TEXT("%s supports the type only if it is an equality node"), *Node->GetClass()->GetName()), Node->GetDataType() == EqualityType, bIsEquality);
		}
	}

	auto TestEquality = [this, EqualNode, NotEqualNode, &TestCompare](const EMovieGraphValueType InType, const FString& InA, const FString& InB, const bool bInEqual, UObject* InTypeObject = nullptr)
	{
		EqualNode->SetDataType(InType, InTypeObject);
		NotEqualNode->SetDataType(InType, InTypeObject);
		TestCompare(EqualNode, InA, InB, bInEqual);
		TestCompare(NotEqualNode, InA, InB, !bInEqual);
	};

	TestEquality(EMovieGraphValueType::Bool, TEXT("true"), TEXT("true"), true);
	TestEquality(EMovieGraphValueType::Bool, TEXT("true"), TEXT("false"), false);
	TestEquality(EMovieGraphValueType::Name, TEXT("Cam_A"), TEXT("cam_a"), true);
	TestEquality(EMovieGraphValueType::Name, TEXT("Cam_A"), TEXT("Cam_B"), false);

	for (const EMovieGraphValueType TextType : { EMovieGraphValueType::String, EMovieGraphValueType::Text })
	{
		EqualNode->bCaseSensitive = false;
		NotEqualNode->bCaseSensitive = false;
		TestEquality(TextType, TEXT("sh010_FX"), TEXT("SH010_fx"), true);
		TestEquality(TextType, TEXT("sh010"), TEXT("sh020"), false);
		TestEquality(TextType, TEXT(""), TEXT(""), true);
		EqualNode->bCaseSensitive = true;
		NotEqualNode->bCaseSensitive = true;
		TestEquality(TextType, TEXT("sh010_FX"), TEXT("SH010_fx"), false);
		TestEquality(TextType, TEXT("sh010_fx"), TEXT("sh010_fx"), true);
	}
	EqualNode->bCaseSensitive = false;
	NotEqualNode->bCaseSensitive = false;

	UEnum* Enum = StaticEnum<EMovieGraphBranchRestriction>();
	TestEquality(EMovieGraphValueType::Enum, TEXT("Globals"), TEXT("Globals"), true, Enum);
	TestEquality(EMovieGraphValueType::Enum, TEXT("Globals"), TEXT("RenderLayer"), false, Enum);
	TestEqual(TEXT("Enum values are reported by name"), EqualNode->GetOperandValue(1), FString(TEXT("RenderLayer")));
	TestTrue(TEXT("Enum pins use the enum"), EqualNode->GetInputPin("A")->Properties.TypeObject == Enum);

	return true;
}

/**
 * 1) Try to connect values of the wrong type, change the data type of connected comparison nodes, and pass invalid types and values
 * 2) Verify mismatched connections are refused or broken, Float and Double stay connected, and invalid requests change nothing
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorComparisonValidationTest, "VirtualProduction.MovieGraph.Operators.ComparisonValidation", OperatorTestFlags);
bool FMovieGraphOperatorComparisonValidationTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture Fixture = MakeBranchFixture("OperatorComparisonValidationTest");
	UMovieGraphComparisonNode* EqualNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphEqualNode>() : nullptr;
	UMovieGraphComparisonNode* LessNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphLessNode>() : nullptr;
	if (!EqualNode || !LessNode)
	{
		AddError(TEXT("Unable to create the graph or the comparison nodes."));
		return false;
	}

	UMovieGraphVariable* IntVariable = AddVariable(Fixture.Graph, "FrameNumber", EMovieGraphValueType::Int32, TEXT("120"));
	UMovieGraphVariable* StringVariable = AddVariable(Fixture.Graph, "Label", EMovieGraphValueType::String, TEXT("abc"));
	UMovieGraphVariable* FloatVariable = AddVariable(Fixture.Graph, "Scale", EMovieGraphValueType::Float, TEXT("0.5"));
	UMovieGraphVariable* EnumVariable = AddVariable(Fixture.Graph, "Restriction", EMovieGraphValueType::Enum, FString(), StaticEnum<EMovieGraphBranchRestriction>());
	EnumVariable->SetValueEnum(static_cast<uint8>(EMovieGraphBranchRestriction::Globals), StaticEnum<EMovieGraphBranchRestriction>());

	// Comparisons adopt the type of an output pin that their inputs could connect to; other nodes' pin types are fixed
	auto MakeVariableOutputPin = [&Fixture](UMovieGraphVariable* InVariable) -> const UMovieGraphPin*
	{
		UMovieGraphVariableNode* VariableNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphVariableNode>();
		VariableNode->SetVariable(InVariable);
		return VariableNode->GetOutputPin(FName(InVariable->GetMemberName()));
	};

	const UMovieGraphPin* IntPin = MakeVariableOutputPin(IntVariable);
	const UMovieGraphPin* StringPin = MakeVariableOutputPin(StringVariable);
	const UMovieGraphPin* EnumPin = MakeVariableOutputPin(EnumVariable);
	UMovieGraphComparisonNode* AdoptingNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphEqualNode>();
	UMovieGraphNotNode* NotNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphNotNode>();
	if (!IntPin || !StringPin || !EnumPin || !AdoptingNode || !NotNode)
	{
		AddError(TEXT("Unable to create the pin type adoption nodes."));
		return false;
	}

	TestTrue(TEXT("Equal can adopt an Int32 output"), AdoptingNode->CanAdoptPinType(IntPin));
	TestTrue(TEXT("Equal adopts an Int32 output"), AdoptingNode->AdoptPinType(IntPin));
	TestEqual(TEXT("... and compares Int32s"), AdoptingNode->GetDataType(), EMovieGraphValueType::Int32);
	TestTrue(TEXT("Equal adopts an enum output"), AdoptingNode->AdoptPinType(EnumPin));
	TestTrue(TEXT("... and compares that enum"), (AdoptingNode->GetDataType() == EMovieGraphValueType::Enum) && (AdoptingNode->GetDataTypeObject() == StaticEnum<EMovieGraphBranchRestriction>()));
	TestFalse(TEXT("A comparison can't adopt an input pin"), AdoptingNode->CanAdoptPinType(LessNode->GetInputPin("A")));
	TestFalse(TEXT("A comparison can't adopt a branch pin"), AdoptingNode->CanAdoptPinType(Fixture.Graph->GetInputNode()->GetOutputPin(UMovieGraphNode::GlobalsPinName)));
	TestFalse(TEXT("A comparison can't adopt a missing pin"), AdoptingNode->CanAdoptPinType(nullptr));
	TestFalse(TEXT("Less can't adopt a String output"), LessNode->CanAdoptPinType(StringPin) || LessNode->AdoptPinType(StringPin));
	TestEqual(TEXT("... and keeps its type"), LessNode->GetDataType(), EMovieGraphValueType::Int32);
	TestFalse(TEXT("NOT's pin types are fixed"), NotNode->CanAdoptPinType(IntPin) || NotNode->AdoptPinType(IntPin));

	// Connections must match the data type
	EqualNode->SetDataType(EMovieGraphValueType::Int32);
	UMovieGraphVariableNode* StringNode = ConnectVariable(Fixture.Graph, StringVariable, EqualNode, "A");
	TestFalse(TEXT("A String can't be connected to an Int32 input"), IsConnectedTo(EqualNode, "A", StringNode));
	EqualNode->SetDataType(EMovieGraphValueType::Enum, StaticEnum<EMovieGraphValueType>());
	UMovieGraphVariableNode* EnumNode = ConnectVariable(Fixture.Graph, EnumVariable, EqualNode, "A");
	TestFalse(TEXT("An enum can't be connected to an input that uses a different enum"), IsConnectedTo(EqualNode, "A", EnumNode));
	EqualNode->SetDataType(EMovieGraphValueType::Enum, StaticEnum<EMovieGraphBranchRestriction>());
	Fixture.Graph->AddLabeledEdge(EnumNode, FName(EnumVariable->GetMemberName()), EqualNode, "A");
	TestTrue(TEXT("An enum can be connected to an input that uses the same enum"), IsConnectedTo(EqualNode, "A", EnumNode));
	EqualNode->SetOperandValue(1, TEXT("Globals"));
	TestTrue(TEXT("A connected enum is compared with the literal"), ResolveBoolResult(EqualNode).Get(false));

	Fixture.Graph->AddLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);
	TestFollowedBranch(*this, TEXT("Connected enum == literal enum"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);

	// Changing the data type breaks connections that no longer match
	EqualNode->SetDataType(EMovieGraphValueType::String);
	TestFalse(TEXT("Changing the type breaks the mismatched connection"), IsConnectedTo(EqualNode, "A", EnumNode));
	TestFalse(TEXT("... on the other side too"), EnumNode->GetOutputPins()[0]->IsConnected());
	TestEqual(TEXT("The pin has the new type"), EqualNode->GetInputPin("A")->Properties.Type, EMovieGraphValueType::String);
	TestNull(TEXT("The pin no longer uses the enum"), EqualNode->GetInputPin("A")->Properties.TypeObject.Get());
	TestEqual(TEXT("Values are reset when the type changes"), EqualNode->GetOperandValue(1), FString());

	Fixture.Graph->AddLabeledEdge(StringNode, FName(StringVariable->GetMemberName()), EqualNode, "A");
	TestTrue(TEXT("A String can be connected to a String input"), IsConnectedTo(EqualNode, "A", StringNode));
	EqualNode->SetOperandValue(1, TEXT("ABC"));
	TestFollowedBranch(*this, TEXT("Connected String == literal String"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	EqualNode->SetDataType(EMovieGraphValueType::String);
	TestTrue(TEXT("Setting the same type keeps connections"), IsConnectedTo(EqualNode, "A", StringNode));
	TestEqual(TEXT("Setting the same type keeps values"), EqualNode->GetOperandValue(1), FString(TEXT("ABC")));
	EqualNode->SetDataType(EMovieGraphValueType::Text);
	TestFalse(TEXT("A String doesn't stay connected to a Text input"), IsConnectedTo(EqualNode, "A", StringNode));

	// Float and Double are compatible
	EqualNode->SetDataType(EMovieGraphValueType::Float);
	UMovieGraphVariableNode* FloatNode = ConnectVariable(Fixture.Graph, FloatVariable, EqualNode, "A");
	EqualNode->SetDataType(EMovieGraphValueType::Double);
	TestTrue(TEXT("A Float stays connected to a Double input"), IsConnectedTo(EqualNode, "A", FloatNode));
	EqualNode->SetOperandValue(1, TEXT("0.5"));
	TestFollowedBranch(*this, TEXT("Connected Float == literal Double"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);

	// Ordering against a connected Int32 (eg, the frame number)
	Fixture.Graph->RemoveLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);
	Fixture.Graph->AddLabeledEdge(LessNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);
	ConnectVariable(Fixture.Graph, IntVariable, LessNode, "B");
	LessNode->SetOperandValue(0, TEXT("100"));
	TestFollowedBranch(*this, TEXT("100 < connected 120"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	IntVariable->SetValueInt32(80);
	TestFollowedBranch(*this, TEXT("100 < connected 80"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::False);

	// Unsupported types and mismatched type objects change nothing
	const TArray<UMovieGraphPin*> LessPins = LessNode->GetInputPins();
	for (const EMovieGraphValueType Type : { EMovieGraphValueType::Bool, EMovieGraphValueType::String, EMovieGraphValueType::Name, EMovieGraphValueType::Text, EMovieGraphValueType::Enum, EMovieGraphValueType::Struct })
	{
		LessNode->SetDataType(Type, (Type == EMovieGraphValueType::Enum) ? StaticEnum<EMovieGraphBranchRestriction>() : nullptr);
	}
	TestEqual(TEXT("Less only takes numeric types"), LessNode->GetDataType(), EMovieGraphValueType::Int32);
	TestTrue(TEXT("Rejected types leave the pins unchanged"), LessNode->GetInputPins() == LessPins);
	TestTrue(TEXT("Rejected types leave the connection"), LessNode->GetInputPin("B")->IsConnected());
	TestFalse(TEXT("Less doesn't support String"), LessNode->IsDataTypeSupported(EMovieGraphValueType::String));
	TestTrue(TEXT("Equal supports Text"), EqualNode->IsDataTypeSupported(EMovieGraphValueType::Text));
	TestFalse(TEXT("Equal doesn't support Object"), EqualNode->IsDataTypeSupported(EMovieGraphValueType::Object));

	EqualNode->SetDataType(EMovieGraphValueType::Int32);
	EqualNode->SetDataType(EMovieGraphValueType::Enum);
	EqualNode->SetDataType(EMovieGraphValueType::Int64, StaticEnum<EMovieGraphBranchRestriction>());
	EqualNode->SetDataType(EMovieGraphValueType::Object);
	TestEqual(TEXT("Enum without an enum, a type object for Int64, and Object are rejected"), EqualNode->GetDataType(), EMovieGraphValueType::Int32);

	// Invalid values and indices change nothing
	EqualNode->SetOperandValue(0, TEXT("42"));
	for (const TCHAR* InvalidInt32 : { TEXT("abc"), TEXT("1.5"), TEXT("99999999999"), TEXT(""), TEXT("12abc") })
	{
		EqualNode->SetOperandValue(0, InvalidInt32);
	}
	EqualNode->SetOperandValue(2, TEXT("1"));
	EqualNode->SetOperandValue(-1, TEXT("1"));
	TestEqual(TEXT("Invalid Int32 values are rejected"), EqualNode->GetOperandValue(0), FString(TEXT("42")));
	TestEqual(TEXT("Getting an invalid index returns an empty string"), EqualNode->GetOperandValue(2), FString());

	EqualNode->SetDataType(EMovieGraphValueType::Byte);
	EqualNode->SetOperandValue(0, TEXT("255"));
	EqualNode->SetOperandValue(0, TEXT("256"));
	EqualNode->SetOperandValue(0, TEXT("-1"));
	TestEqual(TEXT("Byte values must fit in a byte"), EqualNode->GetOperandValue(0), FString(TEXT("255")));

	EqualNode->SetDataType(EMovieGraphValueType::Bool);
	EqualNode->SetOperandValue(0, TEXT("TRUE"));
	EqualNode->SetOperandValue(0, TEXT("maybe"));
	TestEqual(TEXT("Bool values are true or false"), EqualNode->GetOperandValue(0), FString(TEXT("true")));
	bool bBoolValue = false;
	TestTrue(TEXT("A Bool can have surrounding whitespace"), UMovieGraphOperatorNode::ParseBool(TEXT(" false "), bBoolValue) && !bBoolValue);
	TestTrue(TEXT("A numeric Bool is a decimal whole number, so 08 is true"), UMovieGraphOperatorNode::ParseBool(TEXT("08"), bBoolValue) && bBoolValue);
	TestTrue(TEXT("... and 010 is true"), UMovieGraphOperatorNode::ParseBool(TEXT("010"), bBoolValue) && bBoolValue);
	TestTrue(TEXT("... and 00 is false"), UMovieGraphOperatorNode::ParseBool(TEXT("00"), bBoolValue) && !bBoolValue);
	TestFalse(TEXT("A hexadecimal number isn't a Bool"), UMovieGraphOperatorNode::ParseBool(TEXT("0x1"), bBoolValue));
	TestFalse(TEXT("Other words aren't Bools"), UMovieGraphOperatorNode::ParseBool(TEXT("yes"), bBoolValue));

	EqualNode->SetDataType(EMovieGraphValueType::Double);
	EqualNode->SetOperandValue(0, TEXT("-1.5e2"));
	EqualNode->SetOperandValue(0, TEXT("1.5.2"));
	EqualNode->SetOperandValue(0, TEXT("e5"));
	EqualNode->SetOperandValue(0, TEXT("1e400"));
	EqualNode->SetOperandValue(0, TEXT("-1e400"));
	double DoubleValue = 0.0;
	TestTrue(TEXT("Double values are numbers"), UMovieGraphOperatorNode::ParseFloatingPoint(EqualNode->GetOperandValue(0), DoubleValue) && (DoubleValue == -150.0));
	TestFalse(TEXT("Overflowing doubles are rejected by the parser"), UMovieGraphOperatorNode::ParseFloatingPoint(TEXT("1e400"), DoubleValue));
	TestFalse(TEXT("NaN is rejected by the parser"), UMovieGraphOperatorNode::ParseFloatingPoint(TEXT("nan"), DoubleValue));
	TestFalse(TEXT("Infinity is rejected by the parser"), UMovieGraphOperatorNode::ParseFloatingPoint(TEXT("inf"), DoubleValue));

	EqualNode->SetDataType(EMovieGraphValueType::Float);
	EqualNode->SetOperandValue(0, TEXT("1.25"));
	EqualNode->SetOperandValue(0, TEXT("1e40"));
	EqualNode->SetOperandValue(0, TEXT("-1e40"));
	TestTrue(TEXT("Float overflow is rejected without replacing the previous value"),
		UMovieGraphOperatorNode::ParseFloatingPoint(EqualNode->GetOperandValue(0), DoubleValue) && (DoubleValue == 1.25));

	EqualNode->SetDataType(EMovieGraphValueType::Enum, StaticEnum<EMovieGraphBranchRestriction>());
	EqualNode->SetOperandValue(0, TEXT("RenderLayer"));
	EqualNode->SetOperandValue(0, TEXT("NotAnEnumerator"));
	TestEqual(TEXT("Enum values must be enumerators"), EqualNode->GetOperandValue(0), FString(TEXT("RenderLayer")));

	// A combination of flags is given as names separated by '|', and every name must be a flag
	UEnum* FlagsEnum = NewObject<UEnum>();
	const FString FlagsPrefix = FlagsEnum->GetName() + TEXT("::");
	TArray<TPair<FName, int64>> FlagValues = {
		{ FName(FlagsPrefix + TEXT("FlagA")), 1 },
		{ FName(FlagsPrefix + TEXT("FlagB")), 2 },
		{ FName(FlagsPrefix + TEXT("FlagC")), 4 }
	};
	if (!TestTrue(TEXT("Test flags enum is initialized"), FlagsEnum->SetEnums(
		FlagValues, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::uint8, EEnumFlags::Flags, UEnum::EAddMaxKeyIfMissing::No)))
	{
		return false;
	}

	int64 EnumValue = 0;
	TestTrue(TEXT("A combination of flags parses"), UMovieGraphOperatorNode::ParseEnum(TEXT("FlagA | FlagC"), FlagsEnum, EnumValue) && (EnumValue == 5));
	TestTrue(TEXT("No flags is an empty string"), UMovieGraphOperatorNode::ParseEnum(FString(), FlagsEnum, EnumValue) && (EnumValue == 0));
	for (const TCHAR* MalformedValue : { TEXT("|"), TEXT("FlagA |"), TEXT("| FlagA"), TEXT("FlagA || FlagB"), TEXT("FlagA | | FlagB"), TEXT("FlagA | FlagD") })
	{
		TestFalse(FString::Printf(TEXT("'%s' isn't a combination of flags"), MalformedValue), UMovieGraphOperatorNode::ParseEnum(MalformedValue, FlagsEnum, EnumValue));
	}

	return true;
}

/**
 * 1) Resolve an empty job override repeatedly and verify that serialized resolution allocates no value containers
 * 2) Change the variable's type and verify that the override (of the old type) is ignored in favor of the graph value
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorVariableResolutionTest, "VirtualProduction.MovieGraph.Operators.VariableResolutionAllocations", OperatorTestFlags);
bool FMovieGraphOperatorVariableResolutionTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorVariableResolutionTest");
	UMovieGraphVariable* Variable = Graph ? AddVariable(Graph, "Label", EMovieGraphValueType::String, TEXT("default")) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the variable."));
		return false;
	}

	UMovieGraphVariableNode* Node = Graph->ConstructRuntimeNode<UMovieGraphVariableNode>();
	Node->SetVariable(Variable);
	UMoviePipelineExecutorJob* Job = NewObject<UMoviePipelineExecutorJob>();
	Job->SetGraphPreset(Graph);
	UMovieJobVariableAssignmentContainer* Assignments = Job->GetOrCreateJobVariableAssignmentsForGraph(Graph);
	if (!TestNotNull(TEXT("Job assignments exist"), Assignments))
	{
		return false;
	}
	check(Assignments);

	TestTrue(TEXT("An empty override is enabled"), Assignments->SetValueString(Variable, FString()) && Assignments->SetVariableAssignmentEnableState(Variable, true));
	FMovieGraphEvaluationContext Context;
	Context.UserContext.RootGraph = Graph;
	Context.UserContext.Job = Job;

	auto CountValueContainers = []()
	{
		int32 Count = 0;
		ForEachObjectOfClass(UMovieGraphValueContainer::StaticClass(), [&Count](UObject*) { ++Count; });
		return Count;
	};

	const int32 ContainersBefore = CountValueContainers();
	FString Value;
	for (int32 Index = 0; Index < 16; ++Index)
	{
		Value = TEXT("unchanged");
		TestTrue(TEXT("The job-assigned variable resolves"), Node->ResolveValueForOutputPin("Label", Context, Value));
		TestTrue(TEXT("The empty job override wins over the nonempty graph value"), Value.IsEmpty());
	}
	TestEqual(TEXT("Serialized resolution creates no value-container UObjects"), CountValueContainers(), ContainersBefore);
	TestFalse(TEXT("An unknown output remains unresolved"), Node->ResolveValueForOutputPin("Unknown", Context, Value));
	Assignments->SetVariableAssignmentEnableState(Variable, false);
	TestTrue(TEXT("Disabling the assignment resolves the graph value"), Node->ResolveValueForOutputPin("Label", Context, Value));
	TestEqual(TEXT("The graph default is restored"), Value, FString(TEXT("default")));

	// Assignments are only updated to match the variable's type in the editor, so a cooked or remote render can still have an old one
	TestTrue(TEXT("A String override is enabled"), Assignments->SetValueString(Variable, TEXT("override")) && Assignments->SetVariableAssignmentEnableState(Variable, true));
	Variable->SetValueType(EMovieGraphValueType::Bool);
	Variable->SetValueBool(true);
	if (TestTrue(TEXT("The override still has the variable's old type"), Assignments->GetValueType(Variable) != Variable->GetValueType()))
	{
		Value = TEXT("unchanged");
		TestTrue(TEXT("A variable with an override of its old type resolves"), Node->ResolveValueForOutputPin("Label", Context, Value));
		TestTrue(TEXT("... to the graph value instead of the override"), Value.Equals(TEXT("true"), ESearchCase::IgnoreCase));
	}

	return true;
}

/**
 * 1) Test Contains, Starts With, Ends With, and Matches Wildcard with and without case sensitivity
 * 2) Drive a Branch with Matches Wildcard on the global Shot Name variable, and verify the branch follows the shot name
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorStringNodesTest, "VirtualProduction.MovieGraph.Operators.StringNodes", OperatorTestFlags);
bool FMovieGraphOperatorStringNodesTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture Fixture = MakeBranchFixture("OperatorStringNodesTest");
	UMovieGraphStringOperatorNode* ContainsNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringContainsNode>() : nullptr;
	UMovieGraphStringOperatorNode* StartsWithNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringStartsWithNode>() : nullptr;
	UMovieGraphStringOperatorNode* EndsWithNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringEndsWithNode>() : nullptr;
	UMovieGraphStringOperatorNode* WildcardNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringMatchesWildcardNode>() : nullptr;
	if (!ContainsNode || !StartsWithNode || !EndsWithNode || !WildcardNode)
	{
		AddError(TEXT("Unable to create the graph or the string nodes."));
		return false;
	}

	TestTrue(TEXT("Contains pins"), GetInputPinLabels(ContainsNode) == TArray<FString>{ TEXT("String"), TEXT("Substring") });
	TestTrue(TEXT("Starts With pins"), GetInputPinLabels(StartsWithNode) == TArray<FString>{ TEXT("String"), TEXT("Prefix") });
	TestTrue(TEXT("Ends With pins"), GetInputPinLabels(EndsWithNode) == TArray<FString>{ TEXT("String"), TEXT("Suffix") });
	TestTrue(TEXT("Matches Wildcard pins"), GetInputPinLabels(WildcardNode) == TArray<FString>{ TEXT("String"), TEXT("Pattern") });
	TestEqual(TEXT("String node inputs are Strings"), ContainsNode->GetInputPin("Substring")->Properties.Type, EMovieGraphValueType::String);
	TestFalse(TEXT("String nodes are case insensitive by default"), ContainsNode->bCaseSensitive);

	auto TestString = [this](UMovieGraphStringOperatorNode* InNode, const FString& InString, const FString& InOther, const bool bInCaseSensitive, const bool bInExpected)
	{
		InNode->bCaseSensitive = bInCaseSensitive;
		InNode->SetOperandValue(0, InString);
		InNode->SetOperandValue(1, InOther);
		const FString What = FString::Printf(TEXT("%s('%s', '%s', case sensitive: %s)"), *InNode->GetClass()->GetName(), *InString, *InOther, *LexToString(bInCaseSensitive));
		const TOptional<bool> Result = ResolveBoolResult(InNode);
		if (TestTrue(FString::Printf(TEXT("%s resolves"), *What), Result.IsSet()))
		{
			TestEqual(What, Result.GetValue(), bInExpected);
		}
	};

	TestString(ContainsNode, TEXT("sh010_FX_v2"), TEXT("_fx"), false, true);
	TestString(ContainsNode, TEXT("sh010_FX_v2"), TEXT("_fx"), true, false);
	TestString(ContainsNode, TEXT("sh010_FX_v2"), TEXT("_FX"), true, true);
	TestString(ContainsNode, TEXT("sh010_comp"), TEXT("_fx"), false, false);

	TestString(StartsWithNode, TEXT("SH010_fx"), TEXT("sh0"), false, true);
	TestString(StartsWithNode, TEXT("SH010_fx"), TEXT("sh0"), true, false);
	TestString(StartsWithNode, TEXT("sh010_fx"), TEXT("010"), false, false);

	TestString(EndsWithNode, TEXT("sh010_FX"), TEXT("_fx"), false, true);
	TestString(EndsWithNode, TEXT("sh010_FX"), TEXT("_fx"), true, false);
	TestString(EndsWithNode, TEXT("sh010_fx_v2"), TEXT("_fx"), false, false);

	TestString(WildcardNode, TEXT("sh010_fx"), TEXT("sh0*_fx"), false, true);
	TestString(WildcardNode, TEXT("sh0200_fx"), TEXT("sh0*_fx"), false, true);
	TestString(WildcardNode, TEXT("sh010_comp"), TEXT("sh0*_fx"), false, false);
	TestString(WildcardNode, TEXT("SH010_FX"), TEXT("sh0*_fx"), false, true);
	TestString(WildcardNode, TEXT("SH010_FX"), TEXT("sh0*_fx"), true, false);
	TestString(WildcardNode, TEXT("sh010_fx"), TEXT("sh0?0_*"), false, true);
	TestString(WildcardNode, TEXT("sh0100_fx"), TEXT("sh0?0_*"), false, false);
	TestString(WildcardNode, TEXT("Cam_Main"), TEXT("*"), false, true);

	// Drive a Branch from the global Shot Name variable
	UMovieGraphVariable* ShotNameVariable = FindGlobalVariable(Fixture.Graph, TEXT("shot_name"));
	if (!TestNotNull(TEXT("The graph has the global Shot Name variable"), ShotNameVariable))
	{
		return false;
	}
	check(ShotNameVariable);

	// The global variable sets its type in a game thread task after construction, which hasn't run yet for a graph created in the test
	ShotNameVariable->SetValueType(EMovieGraphValueType::String);

	WildcardNode->bCaseSensitive = false;
	WildcardNode->SetOperandValue(1, TEXT("*_fx*"));
	ConnectVariable(Fixture.Graph, ShotNameVariable, WildcardNode, "String");
	Fixture.Graph->AddLabeledEdge(WildcardNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);

	ShotNameVariable->SetValueString(TEXT("sh010_FX_v1"));
	TestFollowedBranch(*this, TEXT("Shot 'sh010_FX_v1' matches *_fx*"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	ShotNameVariable->SetValueString(TEXT("sh020_comp"));
	TestFollowedBranch(*this, TEXT("Shot 'sh020_comp' doesn't match *_fx*"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::False);

	return true;
}

/**
 * 1) Build NOT(AND(Equal(Camera, "Cam_A"), Contains(Shot, "_fx"))) from variables, and connect it to a Bool Select node's Selected Option and to
 *    an exposed Bool property on the Global Output Settings node
 * 2) Verify the Select node follows the matching option and the property gets the operator's value
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorChainTest, "VirtualProduction.MovieGraph.Operators.ChainedOperators", OperatorTestFlags);
bool FMovieGraphOperatorChainTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorChainTest");
	UMovieGraphSelectNode* SelectNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphSelectNode>() : nullptr;
	UMovieGraphGlobalOutputSettingNode* OutputSettingNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphGlobalOutputSettingNode>() : nullptr;
	UMovieGraphDeferredRenderPassNode* TrueNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>() : nullptr;
	UMovieGraphPathTracerRenderPassNode* FalseNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphPathTracerRenderPassNode>() : nullptr;
	UMovieGraphComparisonNode* EqualNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphEqualNode>() : nullptr;
	UMovieGraphStringOperatorNode* ContainsNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphStringContainsNode>() : nullptr;
	UMovieGraphAndNode* AndNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphAndNode>() : nullptr;
	UMovieGraphNotNode* NotNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphNotNode>() : nullptr;
	if (!SelectNode || !OutputSettingNode || !TrueNode || !FalseNode || !EqualNode || !ContainsNode || !AndNode || !NotNode)
	{
		AddError(TEXT("Unable to create the graph or its nodes."));
		return false;
	}

	SelectNode->SetDataType(EMovieGraphValueType::Bool);
	SelectNode->SetOptions({ TEXT("true"), TEXT("false") });
	Graph->AddLabeledEdge(TrueNode, NAME_None, SelectNode, "true");
	Graph->AddLabeledEdge(FalseNode, NAME_None, SelectNode, "false");
	Graph->AddLabeledEdge(SelectNode, NAME_None, OutputSettingNode, NAME_None);
	Graph->AddLabeledEdge(OutputSettingNode, NAME_None, Graph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);

	const FName OverwritePropertyName = GET_MEMBER_NAME_CHECKED(UMovieGraphGlobalOutputSettingNode, bOverwriteExistingOutput);
	OutputSettingNode->PromotePropertyToPin(OverwritePropertyName);

	UMovieGraphVariable* CameraVariable = AddVariable(Graph, "Camera", EMovieGraphValueType::String, TEXT("Cam_A"));
	UMovieGraphVariable* ShotVariable = AddVariable(Graph, "Shot", EMovieGraphValueType::String, TEXT("sh010_fx"));
	ConnectVariable(Graph, CameraVariable, EqualNode, "A");
	EqualNode->SetOperandValue(1, TEXT("Cam_A"));
	ConnectVariable(Graph, ShotVariable, ContainsNode, "String");
	ContainsNode->SetOperandValue(1, TEXT("_fx"));
	Graph->AddLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, AndNode, "A");
	Graph->AddLabeledEdge(ContainsNode, UMovieGraphOperatorNode::ResultPinName, AndNode, "B");
	Graph->AddLabeledEdge(AndNode, UMovieGraphOperatorNode::ResultPinName, NotNode, "A");
	Graph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, SelectNode, "Selected Option");
	Graph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, OutputSettingNode, OverwritePropertyName);
	TestTrue(TEXT("NOT is connected to the Select node"), IsConnectedTo(SelectNode, "Selected Option", NotNode));
	TestTrue(TEXT("NOT is connected to the exposed property"), IsConnectedTo(OutputSettingNode, OverwritePropertyName, NotNode));

	// The Select node's own selection would follow the "true" option; the connected value must win
	SelectNode->SetSelectedOption(TEXT("true"));

	struct FCase
	{
		const TCHAR* Camera;
		const TCHAR* Shot;
		bool bExpected;
	};

	for (const FCase& Case : { FCase{ TEXT("Cam_A"), TEXT("sh010_fx"), false }, FCase{ TEXT("Cam_B"), TEXT("sh010_fx"), true }, FCase{ TEXT("Cam_A"), TEXT("sh010_comp"), true } })
	{
		CameraVariable->SetValueString(Case.Camera);
		ShotVariable->SetValueString(Case.Shot);
		const FString What = FString::Printf(TEXT("NOT(Camera '%s' == 'Cam_A' AND Shot '%s' contains '_fx')"), Case.Camera, Case.Shot);

		FMovieGraphTraversalContext Context;
		Context.RootGraph = Graph;
		const UMovieGraphEvaluatedConfig* EvaluatedConfig = Flatten(*this, Graph, Context);
		if (!EvaluatedConfig)
		{
			return false;
		}

		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const bool bFollowedTrue = EvaluatedConfig->GetSettingForBranch(UMovieGraphDeferredRenderPassNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch) != nullptr;
		const bool bFollowedFalse = EvaluatedConfig->GetSettingForBranch(UMovieGraphPathTracerRenderPassNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch) != nullptr;
		TestEqual(FString::Printf(TEXT("%s: the Select node follows the 'true' option"), *What), bFollowedTrue, Case.bExpected);
		TestEqual(FString::Printf(TEXT("%s: the Select node follows the 'false' option"), *What), bFollowedFalse, !Case.bExpected);

		const UMovieGraphGlobalOutputSettingNode* EvaluatedOutputSetting = Cast<UMovieGraphGlobalOutputSettingNode>(
			EvaluatedConfig->GetSettingForBranch(UMovieGraphGlobalOutputSettingNode::StaticClass(), UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch));
		if (TestNotNull(FString::Printf(TEXT("%s: the output settings are evaluated"), *What), EvaluatedOutputSetting))
		{
			check(EvaluatedOutputSetting);
			TestTrue(FString::Printf(TEXT("%s: the exposed property is overridden"), *What), EvaluatedOutputSetting->bOverride_bOverwriteExistingOutput != 0);
			TestEqual(FString::Printf(TEXT("%s: the exposed property"), *What), EvaluatedOutputSetting->bOverwriteExistingOutput, Case.bExpected);
		}
	}

	return true;
}

/**
 * 1) In a subgraph, connect the subgraph's Bool input to NOT, and NOT to a Branch; in the parent graph, connect a variable to the subgraph node's input
 * 2) Verify the operator resolves its input through the subgraph node into the parent graph (not the input's default value)
 * 3) Verify the subgraph on its own uses the input's default value
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorSubgraphInputTest, "VirtualProduction.MovieGraph.Operators.SubgraphInput", OperatorTestFlags);
bool FMovieGraphOperatorSubgraphInputTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture SubgraphFixture = MakeBranchFixture("OperatorSubgraphInputTest_Subgraph");
	UMovieGraphConfig* Subgraph = SubgraphFixture.Graph;
	UMovieGraphConfig* ParentGraph = CreateNewMovieGraphConfig("OperatorSubgraphInputTest_Parent");
	if (!SubgraphFixture.IsValid() || !Subgraph || !ParentGraph)
	{
		AddError(TEXT("Unable to create the graphs."));
		return false;
	}

	UMovieGraphNotNode* NotNode = Subgraph->ConstructRuntimeNode<UMovieGraphNotNode>();
	UMovieGraphSubgraphNode* SubgraphNode = ParentGraph->ConstructRuntimeNode<UMovieGraphSubgraphNode>();
	UMovieGraphInput* FlagInput = Subgraph->AddInput(FText::FromString(TEXT("Flag")));
	if (!NotNode || !SubgraphNode || !FlagInput)
	{
		AddError(TEXT("Unable to create the graphs, the nodes, or the subgraph input."));
		return false;
	}

	// The input's default value is the opposite of the parent's value, so using it by mistake changes the result
	FlagInput->bIsBranch = false;
	FlagInput->SetValueType(EMovieGraphValueType::Bool);
	FlagInput->SetValueBool(false);
	Subgraph->GetInputNode()->UpdatePins();

	const FName FlagPinName(FlagInput->GetMemberName());
	Subgraph->AddLabeledEdge(Subgraph->GetInputNode(), FlagPinName, NotNode, "A");
	Subgraph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, SubgraphFixture.Branch, ConditionPinName);
	TestTrue(TEXT("NOT is connected to the subgraph's input"), IsConnectedTo(NotNode, "A", Subgraph->GetInputNode()));

	SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	ParentGraph->AddLabeledEdge(SubgraphNode, UMovieGraphNode::GlobalsPinName, ParentGraph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);
	UMovieGraphVariable* ParentVariable = AddVariable(ParentGraph, "ParentFlag", EMovieGraphValueType::Bool, TEXT("true"));
	ConnectVariable(ParentGraph, ParentVariable, SubgraphNode, FlagPinName);
	TestTrue(TEXT("The parent variable is connected to the subgraph node"), SubgraphNode->GetInputPin(FlagPinName) && SubgraphNode->GetInputPin(FlagPinName)->IsConnected());

	FMovieGraphTraversalContext ParentContext;
	ParentContext.RootGraph = ParentGraph;
	TestFollowedBranch(*this, TEXT("NOT(parent true)"), ParentGraph, ParentContext, EFollowedBranch::False);
	ParentVariable->SetValueBool(false);
	FlagInput->SetValueBool(true);
	TestFollowedBranch(*this, TEXT("NOT(parent false)"), ParentGraph, ParentContext, EFollowedBranch::True);

	TestFollowedBranch(*this, TEXT("The subgraph on its own uses the input's default (true)"), Subgraph, SubgraphFixture.MakeContext(), EFollowedBranch::False);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorRepeatedSubgraphTest, "VirtualProduction.MovieGraph.Operators.RepeatedSubgraphInvocations", OperatorTestFlags);
bool FMovieGraphOperatorRepeatedSubgraphTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture Fixture = MakeBranchFixture("OperatorRepeatedSubgraphTest_Parent");
	UMovieGraphConfig* Subgraph = CreateNewMovieGraphConfig("OperatorRepeatedSubgraphTest_Subgraph");
	UMovieGraphInput* FlagInput = Subgraph->AddInput(INVTEXT("Flag"));
	UMovieGraphOutput* ResultOutput = Subgraph->AddOutput();
	UMovieGraphNotNode* NotNode = Subgraph->ConstructRuntimeNode<UMovieGraphNotNode>();
	UMovieGraphSubgraphNode* FirstInstance = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphSubgraphNode>() : nullptr;
	UMovieGraphSubgraphNode* SecondInstance = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphSubgraphNode>() : nullptr;
	if (!FlagInput || !ResultOutput || !NotNode || !FirstInstance || !SecondInstance)
	{
		AddError(TEXT("Unable to create the repeated subgraph fixture."));
		return false;
	}

	FlagInput->bIsBranch = false;
	FlagInput->SetValueType(EMovieGraphValueType::Bool);
	ResultOutput->bIsBranch = false;
	ResultOutput->SetValueType(EMovieGraphValueType::Bool);
	Subgraph->GetInputNode()->UpdatePins();
	Subgraph->GetOutputNode()->UpdatePins();
	const FName FlagPinName(FlagInput->GetMemberName());
	const FName ResultPinName(ResultOutput->GetMemberName());
	Subgraph->AddLabeledEdge(Subgraph->GetInputNode(), FlagPinName, NotNode, "A");
	Subgraph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, Subgraph->GetOutputNode(), ResultPinName);

	FirstInstance->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	SecondInstance->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	UMovieGraphVariable* Variable = AddVariable(Fixture.Graph, "Flag", EMovieGraphValueType::Bool, TEXT("false"));
	ConnectVariable(Fixture.Graph, Variable, FirstInstance, FlagPinName);
	Fixture.Graph->AddLabeledEdge(FirstInstance, ResultPinName, SecondInstance, FlagPinName);
	Fixture.Graph->AddLabeledEdge(SecondInstance, ResultPinName, Fixture.Branch, ConditionPinName);

	for (const bool bValue : { false, true })
	{
		Variable->SetValueBool(bValue);
		TestFollowedBranch(*this, TEXT("Two invocations of the same NOT subgraph preserve the input"), Fixture.Graph, Fixture.MakeContext(),
			bValue ? EFollowedBranch::True : EFollowedBranch::False);
	}

	// A pass-through graph revisits the same input/output pins across invocations without revisiting an operator.
	Subgraph->RemoveLabeledEdge(Subgraph->GetInputNode(), FlagPinName, NotNode, "A");
	Subgraph->RemoveLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, Subgraph->GetOutputNode(), ResultPinName);
	Subgraph->AddLabeledEdge(Subgraph->GetInputNode(), FlagPinName, Subgraph->GetOutputNode(), ResultPinName);
	for (const bool bValue : { false, true })
	{
		Variable->SetValueBool(bValue);
		TestFollowedBranch(*this, TEXT("Two pass-through invocations preserve the input"), Fixture.Graph, Fixture.MakeContext(),
			bValue ? EFollowedBranch::True : EFollowedBranch::False);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorEmptyStringTest, "VirtualProduction.MovieGraph.Operators.EmptyStringInputs", OperatorTestFlags);
bool FMovieGraphOperatorEmptyStringTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture Fixture = MakeBranchFixture("OperatorEmptyStringTest_Parent");
	UMovieGraphEqualNode* EqualNode = Fixture.IsValid() ? Fixture.Graph->ConstructRuntimeNode<UMovieGraphEqualNode>() : nullptr;
	if (!EqualNode)
	{
		AddError(TEXT("Unable to create the empty string fixture."));
		return false;
	}

	UMovieGraphVariable* Variable = AddVariable(Fixture.Graph, "String", EMovieGraphValueType::String, FString());
	UMovieGraphVariableNode* VariableNode = ConnectVariable(Fixture.Graph, Variable, EqualNode, "A");
	Fixture.Graph->AddLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, Fixture.Branch, ConditionPinName);
	EqualNode->SetOperandValue(1, FString());
	TestFollowedBranch(*this, TEXT("A connected empty string equals an empty literal"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	Variable->SetValueString(TEXT("populated"));
	TestFollowedBranch(*this, TEXT("A non-empty string does not equal an empty literal"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::False);
	Variable->SetValueString(FString());

	for (UClass* NodeClass : { UMovieGraphStringContainsNode::StaticClass(), UMovieGraphStringStartsWithNode::StaticClass(),
		UMovieGraphStringEndsWithNode::StaticClass(), UMovieGraphStringMatchesWildcardNode::StaticClass() })
	{
		UMovieGraphStringOperatorNode* StringNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringOperatorNode>(NodeClass);
		ConnectVariable(Fixture.Graph, Variable, StringNode, "String");
		const bool bIsWildcard = NodeClass == UMovieGraphStringMatchesWildcardNode::StaticClass();
		StringNode->SetOperandValue(1, bIsWildcard ? TEXT("*") : TEXT("x"));
		const TOptional<bool> Result = ResolveBoolResult(StringNode);
		if (TestTrue(TEXT("A string operator with a connected empty string resolves"), Result.IsSet()))
		{
			TestEqual(TEXT("The string operator evaluates the empty string"), Result.GetValue(), bIsWildcard);
		}
	}

	struct FEmptySecondInputCase
	{
		UClass* NodeClass;
		FName PinName;
	};

	// Every string contains, starts with, and ends with the empty string
	for (const FEmptySecondInputCase& Case : { FEmptySecondInputCase{ UMovieGraphStringContainsNode::StaticClass(), "Substring" },
		FEmptySecondInputCase{ UMovieGraphStringStartsWithNode::StaticClass(), "Prefix" }, FEmptySecondInputCase{ UMovieGraphStringEndsWithNode::StaticClass(), "Suffix" } })
	{
		UMovieGraphStringOperatorNode* StringNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphStringOperatorNode>(Case.NodeClass);
		StringNode->SetOperandValue(0, TEXT("sh010_fx"));
		ConnectVariable(Fixture.Graph, Variable, StringNode, Case.PinName);
		const FString What = FString::Printf(TEXT("%s with a connected empty %s"), *Case.NodeClass->GetName(), *Case.PinName.ToString());
		const TOptional<bool> Result = ResolveBoolResult(StringNode);
		if (TestTrue(FString::Printf(TEXT("%s resolves"), *What), Result.IsSet()))
		{
			TestTrue(What, Result.GetValue());
		}
	}

	UMovieGraphInput* RootInput = Fixture.Graph->AddInput(INVTEXT("EmptyInput"));
	RootInput->bIsBranch = false;
	RootInput->SetValueType(EMovieGraphValueType::String);
	Fixture.Graph->GetInputNode()->UpdatePins();
	Fixture.Graph->RemoveLabeledEdge(VariableNode, FName(Variable->GetMemberName()), EqualNode, "A");
	Fixture.Graph->AddLabeledEdge(Fixture.Graph->GetInputNode(), FName(RootInput->GetMemberName()), EqualNode, "A");
	TestFollowedBranch(*this, TEXT("An empty graph input default resolves"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);

	UMovieGraphConfig* Subgraph = CreateNewMovieGraphConfig("OperatorEmptyStringTest_Subgraph");
	UMovieGraphInput* Input = Subgraph->AddInput(INVTEXT("StringInput"));
	UMovieGraphOutput* Output = Subgraph->AddOutput();
	Input->bIsBranch = false;
	Input->SetValueType(EMovieGraphValueType::String);
	Input->SetValueString(TEXT("default"));
	Output->bIsBranch = false;
	Output->SetValueType(EMovieGraphValueType::String);
	Subgraph->GetInputNode()->UpdatePins();
	Subgraph->GetOutputNode()->UpdatePins();
	const FName InputPinName(Input->GetMemberName());
	const FName OutputPinName(Output->GetMemberName());
	Subgraph->AddLabeledEdge(Subgraph->GetInputNode(), InputPinName, Subgraph->GetOutputNode(), OutputPinName);
	UMovieGraphSubgraphNode* SubgraphNode = Fixture.Graph->ConstructRuntimeNode<UMovieGraphSubgraphNode>();
	SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	Fixture.Graph->RemoveLabeledEdge(Fixture.Graph->GetInputNode(), FName(RootInput->GetMemberName()), EqualNode, "A");
	Fixture.Graph->AddLabeledEdge(SubgraphNode, OutputPinName, EqualNode, "A");
	ConnectVariable(Fixture.Graph, Variable, SubgraphNode, InputPinName);
	TestFollowedBranch(*this, TEXT("An empty parent value wins over a non-empty subgraph input default"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);

	Subgraph->RemoveLabeledEdge(Subgraph->GetInputNode(), InputPinName, Subgraph->GetOutputNode(), OutputPinName);
	TestFollowedBranch(*this, TEXT("An empty subgraph output default resolves"), Fixture.Graph, Fixture.MakeContext(), EFollowedBranch::True);
	const FMovieGraphEvaluationContext EvaluationContext;
	FString ResolvedValue;
	TestFalse(TEXT("An unknown graph input pin stays unresolved"), Fixture.Graph->GetInputNode()->ResolveValueForOutputPin("Unknown", EvaluationContext, ResolvedValue));
	TestFalse(TEXT("An unknown subgraph output pin stays unresolved"), SubgraphNode->ResolveValueForOutputPin("Unknown", EvaluationContext, ResolvedValue));

	return true;
}

/**
 * 1) Connect two operators to each other's inputs, and connect an operator to a disabled variable node
 * 2) Verify flattening doesn't recurse forever, the loop is reported, and the Branch follows neither branch for an unresolved condition
 * 3) Verify value-container resolution accepts an empty string and an unknown pin stays unresolved
 * 4) Verify an operator with an invalid number of inputs doesn't resolve
 * 5) Verify an operator that fails inside a subgraph falls back to the subgraph output's default
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorUnresolvedTest, "VirtualProduction.MovieGraph.Operators.CycleAndUnresolvedInputs", OperatorTestFlags);
bool FMovieGraphOperatorUnresolvedTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	const FBranchFixture CycleFixture = MakeBranchFixture("OperatorUnresolvedTest_Cycle");
	UMovieGraphAndNode* FirstNode = CycleFixture.IsValid() ? CycleFixture.Graph->ConstructRuntimeNode<UMovieGraphAndNode>() : nullptr;
	UMovieGraphOrNode* SecondNode = CycleFixture.IsValid() ? CycleFixture.Graph->ConstructRuntimeNode<UMovieGraphOrNode>() : nullptr;
	if (!FirstNode || !SecondNode)
	{
		AddError(TEXT("Unable to create the cycle graph."));
		return false;
	}

	CycleFixture.Graph->AddLabeledEdge(SecondNode, UMovieGraphOperatorNode::ResultPinName, FirstNode, "A");
	CycleFixture.Graph->AddLabeledEdge(FirstNode, UMovieGraphOperatorNode::ResultPinName, SecondNode, "A");
	CycleFixture.Graph->AddLabeledEdge(FirstNode, UMovieGraphOperatorNode::ResultPinName, CycleFixture.Branch, ConditionPinName);
	TestTrue(TEXT("The operators are connected in a loop"), IsConnectedTo(FirstNode, "A", SecondNode) && IsConnectedTo(SecondNode, "A", FirstNode));

	AddExpectedMessage(TEXT("are connected in a loop"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	TestFollowedBranch(*this, TEXT("Operators in a loop"), CycleFixture.Graph, CycleFixture.MakeContext(), EFollowedBranch::Neither);
	TestFalse(TEXT("An operator in a loop doesn't resolve"), ResolveBoolResult(FirstNode).IsSet());

	// Breaking the loop resolves again
	CycleFixture.Graph->RemoveLabeledEdge(FirstNode, UMovieGraphOperatorNode::ResultPinName, SecondNode, "A");
	SecondNode->SetOperandValue(0, TEXT("true"));
	FirstNode->SetOperandValue(1, TEXT("true"));
	TestFollowedBranch(*this, TEXT("(true OR false) AND true"), CycleFixture.Graph, CycleFixture.MakeContext(), EFollowedBranch::True);

	// A connected input whose value can't be resolved (a disabled variable node)
	const FBranchFixture DisabledFixture = MakeBranchFixture("OperatorUnresolvedTest_Disabled");
	UMovieGraphNotNode* NotNode = DisabledFixture.IsValid() ? DisabledFixture.Graph->ConstructRuntimeNode<UMovieGraphNotNode>() : nullptr;
	UMovieGraphVariable* Variable = NotNode ? AddVariable(DisabledFixture.Graph, "Flag", EMovieGraphValueType::Bool, TEXT("true")) : nullptr;
	if (!Variable)
	{
		AddError(TEXT("Unable to create the disabled-input graph."));
		return false;
	}

	UMovieGraphVariableNode* VariableNode = ConnectVariable(DisabledFixture.Graph, Variable, NotNode, "A");
	DisabledFixture.Graph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, DisabledFixture.Branch, ConditionPinName);
	TestFollowedBranch(*this, TEXT("NOT(enabled true)"), DisabledFixture.Graph, DisabledFixture.MakeContext(), EFollowedBranch::False);
	VariableNode->SetDisabled(true);
	TestFollowedBranch(*this, TEXT("NOT(disabled variable)"), DisabledFixture.Graph, DisabledFixture.MakeContext(), EFollowedBranch::Neither);
	TestFalse(TEXT("Operator nodes can't be disabled"), NotNode->CanBeDisabled());

	// The default implementation of the new hook
	VariableNode->SetDisabled(false);
	const FMovieGraphEvaluationContext EvaluationContext;
	FString ResolvedValue;
	TestTrue(TEXT("A variable node resolves through the default hook"), VariableNode->ResolveValueForOutputPin(FName(Variable->GetMemberName()), EvaluationContext, ResolvedValue));
	TestTrue(TEXT("... to the variable's value"), ResolvedValue.Equals(TEXT("true"), ESearchCase::IgnoreCase));
	UMovieGraphVariable* EmptyStringVariable = AddVariable(DisabledFixture.Graph, "EmptyString", EMovieGraphValueType::String, TEXT(""));
	UMovieGraphVariableNode* EmptyStringNode = DisabledFixture.Graph->ConstructRuntimeNode<UMovieGraphVariableNode>();
	EmptyStringNode->SetVariable(EmptyStringVariable);
	TestTrue(TEXT("A valid empty string resolves"), EmptyStringNode->ResolveValueForOutputPin(FName(EmptyStringVariable->GetMemberName()), EvaluationContext, ResolvedValue));
	TestTrue(TEXT("The resolved value is empty"), ResolvedValue.IsEmpty());
	TestFalse(TEXT("An unknown variable pin stays unresolved"), EmptyStringNode->ResolveValueForOutputPin("Unknown", EvaluationContext, ResolvedValue));
	TestFalse(TEXT("An operator only resolves its Result pin"), NotNode->ResolveValueForOutputPin("A", EvaluationContext, ResolvedValue));

	// Data that bypasses the operand API (eg, a damaged asset) can leave an operator with too few inputs
	UMovieGraphNotNode* NoInputsNode = DisabledFixture.Graph->ConstructRuntimeNode<UMovieGraphNotNode>();
	const FArrayProperty* OperandsProperty = FindFProperty<FArrayProperty>(UMovieGraphOperatorNode::StaticClass(), UMovieGraphOperatorNode::GetOperandsPropertyName());
	if (TestNotNull(TEXT("Operator nodes have an Operands property"), OperandsProperty))
	{
		check(OperandsProperty);
		FScriptArrayHelper OperandsHelper(OperandsProperty, OperandsProperty->ContainerPtrToValuePtr<void>(NoInputsNode));
		OperandsHelper.EmptyValues();
		AddExpectedMessage(TEXT("has 0 inputs, but needs between 1 and 1"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		TestFalse(TEXT("An operator with too few inputs doesn't resolve"), ResolveBoolResult(NoInputsNode).IsSet());
	}

	// The fallback to the subgraph output's default is the same one used when any other value inside the subgraph can't be resolved
	const FBranchFixture ParentFixture = MakeBranchFixture("OperatorUnresolvedTest_SubgraphParent");
	UMovieGraphConfig* Subgraph = CreateNewMovieGraphConfig("OperatorUnresolvedTest_Subgraph");
	UMovieGraphOutput* SubgraphOutput = Subgraph ? Subgraph->AddOutput() : nullptr;
	UMovieGraphNotNode* SubgraphNotNode = Subgraph ? Subgraph->ConstructRuntimeNode<UMovieGraphNotNode>() : nullptr;
	UMovieGraphVariable* SubgraphVariable = Subgraph ? AddVariable(Subgraph, "SubgraphFlag", EMovieGraphValueType::Bool, TEXT("true")) : nullptr;
	UMovieGraphSubgraphNode* SubgraphNode = ParentFixture.IsValid() ? ParentFixture.Graph->ConstructRuntimeNode<UMovieGraphSubgraphNode>() : nullptr;
	if (!SubgraphOutput || !SubgraphNotNode || !SubgraphVariable || !SubgraphNode)
	{
		AddError(TEXT("Unable to create the subgraph fallback graphs."));
		return false;
	}

	SubgraphOutput->bIsBranch = false;
	SubgraphOutput->SetValueType(EMovieGraphValueType::Bool);
	SubgraphOutput->SetValueBool(true);
	Subgraph->GetOutputNode()->UpdatePins();
	const FName SubgraphOutputPinName(SubgraphOutput->GetMemberName());
	UMovieGraphVariableNode* SubgraphVariableNode = ConnectVariable(Subgraph, SubgraphVariable, SubgraphNotNode, "A");
	Subgraph->AddLabeledEdge(SubgraphNotNode, UMovieGraphOperatorNode::ResultPinName, Subgraph->GetOutputNode(), SubgraphOutputPinName);
	SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph));
	ParentFixture.Graph->AddLabeledEdge(SubgraphNode, SubgraphOutputPinName, ParentFixture.Branch, ConditionPinName);

	TestFollowedBranch(*this, TEXT("NOT(true) inside a subgraph"), ParentFixture.Graph, ParentFixture.MakeContext(), EFollowedBranch::False);
	SubgraphVariableNode->SetDisabled(true);
	TestFollowedBranch(*this, TEXT("NOT(disabled variable) inside a subgraph uses the subgraph output's default (true)"), ParentFixture.Graph, ParentFixture.MakeContext(),
		EFollowedBranch::True);

	return true;
}

/**
 * 1) Check the node creation menu entries (name, category, keywords) and the descriptive titles with connected and unconnected inputs
 * 2) Check that promoting an input to a variable uses the input's value
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorMenuConnectionsTest, "VirtualProduction.MovieGraph.Operators.MenuConnections", OperatorTestFlags);
bool FMovieGraphOperatorMenuConnectionsTest::RunTest(const FString& Parameters)
{
	SetupTest(this);
	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorMenuConnectionsTest");
	if (!Graph)
	{
		return false;
	}

	const TArray<UClass*> OperatorClasses = {
		UMovieGraphAndNode::StaticClass(), UMovieGraphOrNode::StaticClass(), UMovieGraphNotNode::StaticClass(), UMovieGraphXorNode::StaticClass(),
		UMovieGraphEqualNode::StaticClass(), UMovieGraphNotEqualNode::StaticClass(), UMovieGraphLessNode::StaticClass(), UMovieGraphLessEqualNode::StaticClass(),
		UMovieGraphGreaterNode::StaticClass(), UMovieGraphGreaterEqualNode::StaticClass(), UMovieGraphStringContainsNode::StaticClass(),
		UMovieGraphStringStartsWithNode::StaticClass(), UMovieGraphStringEndsWithNode::StaticClass(), UMovieGraphStringMatchesWildcardNode::StaticClass()
	};
	const UMovieGraphSchema* Schema = GetDefault<UMovieGraphSchema>();
	auto FindAction = [](FGraphContextMenuBuilder& Menu, const UMovieGraphOperatorNode* Operator) -> TSharedPtr<FEdGraphSchemaAction>
	{
		for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
		{
			const TSharedPtr<FEdGraphSchemaAction>& Action = Menu.GetSchemaAction(Index);
			if (Action->GetMenuDescription().EqualTo(Operator->GetNodeTitle()))
			{
				return Action;
			}
		}
		return nullptr;
	};

	for (const EMovieGraphValueType Type : { EMovieGraphValueType::Bool, EMovieGraphValueType::String, EMovieGraphValueType::Int32,
		EMovieGraphValueType::Double, EMovieGraphValueType::Enum, EMovieGraphValueType::Name, EMovieGraphValueType::Object })
	{
		UObject* TypeObject = (Type == EMovieGraphValueType::Enum) ? static_cast<UObject*>(StaticEnum<EMovieGraphBranchRestriction>())
			: ((Type == EMovieGraphValueType::Object) ? UObject::StaticClass() : nullptr);
		UMovieGraphVariable* Variable = AddVariable(Graph, FName(*FString::Printf(TEXT("Source%d"), static_cast<int32>(Type))), Type, FString(), TypeObject);
		UMovieGraphVariableNode* Source = Graph->ConstructRuntimeNode<UMovieGraphVariableNode>();
		Source->SetVariable(Variable);
		UMoviePipelineEdGraph* EditorGraph = UMoviePipelineEdGraph::GetOrCreateEditorGraph(Graph);
		UMoviePipelineEdGraphNodeBase* SourceEditor = CastChecked<UMoviePipelineEdGraphNodeBase>(Source->GraphNode);
		UEdGraphPin* SourcePin = SourceEditor->FindPin(FName(Variable->GetMemberName()), EGPD_Output);
		if (!TestNotNull(TEXT("The source editor pin exists"), SourcePin))
		{
			return false;
		}
		check(SourcePin);

		FGraphContextMenuBuilder Menu(EditorGraph);
		Menu.FromPin = SourcePin;
		Schema->GetGraphContextActions(Menu);
		for (UClass* OperatorClass : OperatorClasses)
		{
			const UMovieGraphOperatorNode* Operator = OperatorClass->GetDefaultObject<UMovieGraphOperatorNode>();
			const UMovieGraphComparisonNode* Comparison = Cast<UMovieGraphComparisonNode>(Operator);
			const bool bExpected = Comparison ? Comparison->IsDataTypeSupported(Type)
				: ((Operator->IsA<UMovieGraphBooleanOperatorNode>() && (Type == EMovieGraphValueType::Bool))
					|| (Operator->IsA<UMovieGraphStringOperatorNode>() && (Type == EMovieGraphValueType::String)));
			TestEqual(FString::Printf(TEXT("%s is offered for source type %d only when it can connect"), *OperatorClass->GetName(), static_cast<int32>(Type)),
				FindAction(Menu, Operator).IsValid(), bExpected);
		}

		const TSharedPtr<FEdGraphSchemaAction> EqualAction = FindAction(Menu, GetDefault<UMovieGraphEqualNode>());
		if (EqualAction)
		{
			UMoviePipelineEdGraphNodeBase* CreatedEditor = CastChecked<UMoviePipelineEdGraphNodeBase>(EqualAction->PerformAction(EditorGraph, SourcePin, FVector2f::ZeroVector, false));
			UMovieGraphComparisonNode* Comparison = CastChecked<UMovieGraphComparisonNode>(CreatedEditor->GetRuntimeNode());
			TestEqual(TEXT("A new comparison adopts the dragged type"), Comparison->GetDataType(), Type);
			TestEqual(TEXT("A new comparison adopts the enum type object"), Comparison->GetDataTypeObject(), TypeObject);
			TestTrue(TEXT("The comparison is wired to the dragged source"), IsConnectedTo(Comparison, "A", Source));
		}
	}

	UMovieGraphStringContainsNode* Contains = Graph->ConstructRuntimeNode<UMovieGraphStringContainsNode>();
	UMovieGraphNotNode* Not = Graph->ConstructRuntimeNode<UMovieGraphNotNode>();
	UMovieGraphBranchNode* Branch = Graph->ConstructRuntimeNode<UMovieGraphBranchNode>();
	UMoviePipelineEdGraph* EditorGraph = UMoviePipelineEdGraph::GetOrCreateEditorGraph(Graph);
	for (UMovieGraphNode* Node : { static_cast<UMovieGraphNode*>(Contains), static_cast<UMovieGraphNode*>(Not), static_cast<UMovieGraphNode*>(Branch) })
	{
		const UMoviePipelineEdGraphNodeBase* EditorNode = CastChecked<UMoviePipelineEdGraphNodeBase>(Node->GraphNode);
		FGraphContextMenuBuilder Menu(EditorGraph);
		Menu.FromPin = EditorNode->FindPin(Node == Contains ? FName("String") : (Node == Not ? FName("A") : FName("True")), EGPD_Input);
		Schema->GetGraphContextActions(Menu);
		for (UClass* OperatorClass : OperatorClasses)
		{
			TestEqual(TEXT("Only Bool input pins offer operators with Bool results"),
				FindAction(Menu, OperatorClass->GetDefaultObject<UMovieGraphOperatorNode>()).IsValid(), Node == Not);
		}
	}
	return true;
}

/** Checks menu labels, descriptive titles, and promotion defaults. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorPresentationTest, "VirtualProduction.MovieGraph.Operators.TitlesAndMenu", OperatorTestFlags);
bool FMovieGraphOperatorPresentationTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	struct FMenuEntry
	{
		UClass* NodeClass;
		const TCHAR* Name;
		const TCHAR* Category;
		const TCHAR* Keyword;
	};

	const TArray<FMenuEntry> MenuEntries = {
		{ UMovieGraphAndNode::StaticClass(), TEXT("AND"), TEXT("Operators|Boolean"), TEXT("&&") },
		{ UMovieGraphOrNode::StaticClass(), TEXT("OR"), TEXT("Operators|Boolean"), TEXT("||") },
		{ UMovieGraphNotNode::StaticClass(), TEXT("NOT"), TEXT("Operators|Boolean"), TEXT("!") },
		{ UMovieGraphXorNode::StaticClass(), TEXT("XOR"), TEXT("Operators|Boolean"), TEXT("xor") },
		{ UMovieGraphEqualNode::StaticClass(), TEXT("Equal (==)"), TEXT("Operators|Comparison"), TEXT("==") },
		{ UMovieGraphNotEqualNode::StaticClass(), TEXT("Not Equal (!=)"), TEXT("Operators|Comparison"), TEXT("!=") },
		{ UMovieGraphLessNode::StaticClass(), TEXT("Less (<)"), TEXT("Operators|Comparison"), TEXT("<") },
		{ UMovieGraphLessEqualNode::StaticClass(), TEXT("Less Equal (<=)"), TEXT("Operators|Comparison"), TEXT("<=") },
		{ UMovieGraphGreaterNode::StaticClass(), TEXT("Greater (>)"), TEXT("Operators|Comparison"), TEXT(">") },
		{ UMovieGraphGreaterEqualNode::StaticClass(), TEXT("Greater Equal (>=)"), TEXT("Operators|Comparison"), TEXT(">=") },
		{ UMovieGraphStringContainsNode::StaticClass(), TEXT("Contains (String)"), TEXT("Operators|String"), TEXT("substring") },
		{ UMovieGraphStringStartsWithNode::StaticClass(), TEXT("Starts With (String)"), TEXT("Operators|String"), TEXT("prefix") },
		{ UMovieGraphStringEndsWithNode::StaticClass(), TEXT("Ends With (String)"), TEXT("Operators|String"), TEXT("suffix") },
		{ UMovieGraphStringMatchesWildcardNode::StaticClass(), TEXT("Matches Wildcard (String)"), TEXT("Operators|String"), TEXT("wildcard") },
	};

	const TArray<UClass*>& MenuNodeClasses = UMovieGraphSchema::GetNodeClasses();
	for (const FMenuEntry& Entry : MenuEntries)
	{
		const UMovieGraphNode* DefaultNode = Entry.NodeClass->GetDefaultObject<UMovieGraphNode>();
		TestTrue(FString::Printf(TEXT("%s is offered in the node creation menu"), Entry.Name), MenuNodeClasses.Contains(Entry.NodeClass) && DefaultNode->CanBeAddedByUser());
		TestEqual(FString::Printf(TEXT("%s menu name"), Entry.Name), DefaultNode->GetNodeTitle().ToString(), FString(Entry.Name));
		TestEqual(FString::Printf(TEXT("%s menu category"), Entry.Name), DefaultNode->GetMenuCategory().ToString(), FString(Entry.Category));
		TestTrue(FString::Printf(TEXT("%s keywords contain '%s'"), Entry.Name, Entry.Keyword), DefaultNode->GetKeywords().ToString().Contains(Entry.Keyword));
	}
	TestFalse(TEXT("The abstract base is not offered"), MenuNodeClasses.Contains(UMovieGraphOperatorNode::StaticClass()));

	UMovieGraphConfig* Graph = CreateNewMovieGraphConfig("OperatorPresentationTest");
	UMovieGraphComparisonNode* EqualNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphEqualNode>() : nullptr;
	UMovieGraphComparisonNode* LessNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphLessNode>() : nullptr;
	UMovieGraphStringOperatorNode* ContainsNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphStringContainsNode>() : nullptr;
	UMovieGraphAndNode* AndNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphAndNode>() : nullptr;
	UMovieGraphNotNode* NotNode = Graph ? Graph->ConstructRuntimeNode<UMovieGraphNotNode>() : nullptr;
	if (!EqualNode || !LessNode || !ContainsNode || !AndNode || !NotNode)
	{
		AddError(TEXT("Unable to create the nodes."));
		return false;
	}

	constexpr bool bGetDescriptive = true;
	UMovieGraphVariable* ShotVariable = AddVariable(Graph, "Shot", EMovieGraphValueType::String, TEXT("sh010"));
	ConnectVariable(Graph, ShotVariable, EqualNode, "A");
	EqualNode->SetOperandValue(1, TEXT("sh010"));
	TestEqual(TEXT("Equal shows the literal it compares a connected input with"), EqualNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("Equal (==)\nA == \"sh010\"")));

	LessNode->SetOperandValue(0, TEXT("3"));
	LessNode->SetOperandValue(1, TEXT("100"));
	TestEqual(TEXT("Less shows both literals"), LessNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("Less (<)\n3 < 100")));
	LessNode->SetDataType(EMovieGraphValueType::Double);
	LessNode->SetOperandValue(0, TEXT("1.5"));
	LessNode->SetOperandValue(1, TEXT("2"));
	TestEqual(TEXT("Floating-point literals are shown as numbers"), LessNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("Less (<)\n1.5 < 2.0")));

	ConnectVariable(Graph, ShotVariable, ContainsNode, "String");
	ContainsNode->SetOperandValue(1, TEXT("_fx"));
	TestEqual(TEXT("Contains shows its substring"), ContainsNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("Contains (String)\nString contains \"_fx\"")));

	Graph->AddLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, AndNode, "A");
	AndNode->SetOperandValue(1, TEXT("true"));
	TestEqual(TEXT("AND shows its literal input"), AndNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("AND\nA AND true")));
	Graph->AddLabeledEdge(ContainsNode, UMovieGraphOperatorNode::ResultPinName, AndNode, "B");
	TestEqual(TEXT("With every input connected, the title is just the name"), AndNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("AND")));
	TestEqual(TEXT("NOT shows its literal input"), NotNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("NOT\nNOT false")));

	// Promoting an input to a variable starts the variable at the input's value
	FMovieGraphPropertyInfo PropertyInfo;
	PropertyInfo.Name = "Substring";
	FString PromotionValue;
	TestTrue(TEXT("Promoting an input provides a default value"), ContainsNode->GetCustomPromotionDefaultValue(PropertyInfo, PromotionValue));
	TestEqual(TEXT("The promotion default is the input's value"), PromotionValue, FString(TEXT("_fx")));
	const TArray<FMovieGraphPropertyInfo> OverrideableProperties = ContainsNode->GetOverrideablePropertyInfo();
	const FMovieGraphPropertyInfo* SubstringInfo = OverrideableProperties.FindByPredicate([](const FMovieGraphPropertyInfo& InInfo) { return InInfo.Name == "Substring"; });
	TestTrue(TEXT("Inputs can be promoted to variables but not toggled off as pins"), SubstringInfo && SubstringInfo->bIsPermanentlyExposed);

	// The editor node rebuilds its title when the node changes, so changing an input value must notify listeners
	auto CountNodeChangedBroadcasts = [ContainsNode](TFunctionRef<void()> InChange) -> int32
	{
		int32 NumBroadcasts = 0;
		const FDelegateHandle NodeChangedHandle = ContainsNode->OnNodeChangedDelegate.AddLambda([&NumBroadcasts](const UMovieGraphNode*)
		{
			++NumBroadcasts;
		});
		InChange();
		ContainsNode->OnNodeChangedDelegate.Remove(NodeChangedHandle);
		return NumBroadcasts;
	};

	TestTrue(TEXT("Setting an input value notifies that the node changed"), CountNodeChangedBroadcasts([ContainsNode]()
	{
		ContainsNode->SetOperandValue(1, TEXT("_bg"));
	}) > 0);

	FPropertyChangedEvent OperandsChangedEvent(FindFProperty<FProperty>(UMovieGraphOperatorNode::StaticClass(), UMovieGraphOperatorNode::GetOperandsPropertyName()));
	TestTrue(TEXT("Editing an input value in the Details panel notifies that the node changed"), CountNodeChangedBroadcasts([ContainsNode, &OperandsChangedEvent]()
	{
		ContainsNode->PostEditChangeProperty(OperandsChangedEvent);
	}) > 0);

	// Connections don't change the node, but its title describes them; the graph editor caches node titles until the schema's
	// visualization cache is cleared
	const UMoviePipelineEdGraph* EditorGraph = UMoviePipelineEdGraph::GetOrCreateEditorGraph(Graph);
	const UEdGraphSchema* EditorSchema = EditorGraph ? EditorGraph->GetSchema() : nullptr;
	const UMoviePipelineEdGraphNodeBase* EqualEditorNode = Cast<UMoviePipelineEdGraphNodeBase>(EqualNode->GraphNode);
	const UMoviePipelineEdGraphNodeBase* NotEditorNode = Cast<UMoviePipelineEdGraphNodeBase>(NotNode->GraphNode);
	if (!TestNotNull(TEXT("The graph has an editor schema"), EditorSchema) || !TestNotNull(TEXT("Equal has an editor node"), EqualEditorNode)
		|| !TestNotNull(TEXT("NOT has an editor node"), NotEditorNode))
	{
		return false;
	}
	check(EditorSchema && EqualEditorNode && NotEditorNode);

	int32 TitleCacheId = EditorSchema->GetCurrentVisualizationCacheID();
	UEdGraphPin* EqualResultEdPin = EqualEditorNode->FindPin(UMovieGraphOperatorNode::ResultPinName, EGPD_Output);
	UEdGraphPin* NotInputEdPin = NotEditorNode->FindPin(FName("A"), EGPD_Input);
	if (!EqualResultEdPin || !NotInputEdPin)
	{
		AddError(TEXT("Unable to find the editor pins to connect."));
		return false;
	}

	if (!TestTrue(TEXT("Connecting an input in the editor succeeds"), EditorSchema->TryCreateConnection(EqualResultEdPin, NotInputEdPin)))
	{
		return false;
	}
	TestTrue(TEXT("Connecting an input refreshes node titles"), EditorSchema->IsCacheVisualizationOutOfDate(TitleCacheId));
	TestEqual(TEXT("A connected NOT input is shown by name"), NotNode->GetNodeTitle(bGetDescriptive).ToString(), FString(TEXT("NOT")));

	TitleCacheId = EditorSchema->GetCurrentVisualizationCacheID();
	EditorSchema->BreakPinLinks(*NotInputEdPin, true);
	TestTrue(TEXT("Disconnecting an input refreshes node titles"), EditorSchema->IsCacheVisualizationOutOfDate(TitleCacheId));

	return true;
}

/**
 * 1) Save a graph with an AND node that has an added input, connections, and values, and an Equal node that compares enums; load a copy
 * 2) Verify the inputs, values, pins, connections, and evaluation are loaded, and that duplicated nodes have their own inputs
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorSaveLoadTest, "VirtualProduction.MovieGraph.Operators.SaveAndLoad", OperatorTestFlags);
bool FMovieGraphOperatorSaveLoadTest::RunTest(const FString& Parameters)
{
	SetupTest(this);

	// Each run gets its own mount, so leftovers from earlier runs are never discovered
	// Packages stay loaded after the test, so the mount root (and so the package names) are unique too
	const FString RunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString MountRoot = FString::Printf(TEXT("/MovieGraphOperatorNodeTests_%s/"), *RunId);
	const FString MountContentDir = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MovieGraphOperatorNodeTests"), RunId) + TEXT("/");
	FPackageName::RegisterMountPoint(MountRoot, MountContentDir);
	ON_SCOPE_EXIT
	{
		FPackageName::UnRegisterMountPoint(MountRoot, MountContentDir);
	};

	const FString AssetName = TEXT("OperatorGraph");
	const FString PackageName = MountRoot + AssetName;
	const FString CopyPackageName = MountRoot + AssetName + TEXT("_Copy");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	const FString CopyFilename = FPackageName::LongPackageNameToFilename(CopyPackageName, FPackageName::GetAssetPackageExtension());

	UPackage* Package = CreatePackage(*PackageName);
	UMovieGraphConfig* Graph = NewObject<UMovieGraphConfig>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	UPackage* CopyPackage = nullptr;
	ON_SCOPE_EXIT
	{
		for (UPackage* PackageToRelease : { Package, CopyPackage })
		{
			if (PackageToRelease)
			{
				ResetLoaders(PackageToRelease);
				ForEachObjectWithPackage(PackageToRelease, [](UObject* Object) { Object->ClearFlags(RF_Standalone); return true; });
			}
		}
		IFileManager::Get().Delete(*Filename);
		IFileManager::Get().Delete(*CopyFilename);
		IFileManager::Get().DeleteDirectory(*MountContentDir, false, true);
	};

	UMovieGraphBranchNode* BranchNode = Graph->ConstructRuntimeNode<UMovieGraphBranchNode>();
	UMovieGraphDeferredRenderPassNode* TrueNode = Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphPathTracerRenderPassNode* FalseNode = Graph->ConstructRuntimeNode<UMovieGraphPathTracerRenderPassNode>();
	UMovieGraphAndNode* AndNode = Graph->ConstructRuntimeNode<UMovieGraphAndNode>();
	UMovieGraphComparisonNode* EqualNode = Graph->ConstructRuntimeNode<UMovieGraphEqualNode>();
	UMovieGraphVariable* Variable = AddVariable(Graph, "Flag", EMovieGraphValueType::Bool, TEXT("true"));
	if (!BranchNode || !TrueNode || !FalseNode || !AndNode || !EqualNode || !Variable)
	{
		AddError(TEXT("Unable to create the graph and nodes."));
		return false;
	}

	Graph->AddLabeledEdge(BranchNode, NAME_None, Graph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);
	Graph->AddLabeledEdge(TrueNode, NAME_None, BranchNode, "True");
	Graph->AddLabeledEdge(FalseNode, NAME_None, BranchNode, "False");
	Graph->AddLabeledEdge(AndNode, UMovieGraphOperatorNode::ResultPinName, BranchNode, ConditionPinName);

	AndNode->SetNumOperands(3);
	ConnectVariable(Graph, Variable, AndNode, "C");
	AndNode->SetOperandValue(0, TEXT("true"));
	AndNode->SetOperandValue(1, TEXT("true"));
	Graph->AddLabeledEdge(EqualNode, UMovieGraphOperatorNode::ResultPinName, AndNode, "B");
	EqualNode->SetDataType(EMovieGraphValueType::Enum, StaticEnum<EMovieGraphBranchRestriction>());
	EqualNode->SetOperandValue(0, TEXT("RenderLayer"));
	EqualNode->SetOperandValue(1, TEXT("RenderLayer"));
	EqualNode->bCaseSensitive = true;

	FMovieGraphTraversalContext Context;
	Context.RootGraph = Graph;
	TestFollowedBranch(*this, TEXT("Before saving"), Graph, Context, EFollowedBranch::True);

	// Duplicated operators get their own operand containers
	const TArray<UMovieGraphNode*> Duplicates = Graph->DuplicateNodes({ AndNode });
	UMovieGraphAndNode* DuplicateAndNode = Duplicates.IsEmpty() ? nullptr : Cast<UMovieGraphAndNode>(Duplicates[0]);
	if (TestNotNull(TEXT("The AND node is duplicated"), DuplicateAndNode))
	{
		check(DuplicateAndNode);
		TestEqual(TEXT("The duplicate has the added input"), DuplicateAndNode->GetNumOperands(), 3);
		TestTrue(TEXT("The duplicate's inputs are its own"), (DuplicateAndNode->GetOperandContainers()[2] != AndNode->GetOperandContainers()[2])
			&& (DuplicateAndNode->GetOperandContainers()[2]->GetOuter() == DuplicateAndNode));
		DuplicateAndNode->SetOperandValue(0, TEXT("false"));
		TestEqual(TEXT("Changing the duplicate's input leaves the original"), AndNode->GetOperandValue(0), FString(TEXT("true")));
		Graph->RemoveNode(DuplicateAndNode);
	}

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("The package is saved"), UPackage::SavePackage(Package, Graph, *Filename, SaveArgs)))
	{
		return false;
	}

	// Load a copy, so the objects already in memory aren't returned
	if (!TestTrue(TEXT("The package is copied"), IFileManager::Get().Copy(*CopyFilename, *Filename) == COPY_OK))
	{
		return false;
	}

	CopyPackage = LoadPackage(nullptr, *CopyPackageName, LOAD_None);
	UMovieGraphConfig* LoadedGraph = CopyPackage ? FindObject<UMovieGraphConfig>(CopyPackage, *AssetName) : nullptr;
	if (!TestNotNull(TEXT("The graph is loaded"), LoadedGraph) || !TestTrue(TEXT("The loaded graph is a different object"), LoadedGraph != Graph))
	{
		return false;
	}
	check(LoadedGraph);

	UMovieGraphAndNode* LoadedAndNode = nullptr;
	UMovieGraphComparisonNode* LoadedEqualNode = nullptr;
	for (UMovieGraphNode* Node : LoadedGraph->GetNodes())
	{
		LoadedAndNode = Cast<UMovieGraphAndNode>(Node) ? Cast<UMovieGraphAndNode>(Node) : LoadedAndNode;
		LoadedEqualNode = Cast<UMovieGraphEqualNode>(Node) ? Cast<UMovieGraphEqualNode>(Node) : LoadedEqualNode;
	}
	if (!TestNotNull(TEXT("The AND node is loaded"), LoadedAndNode) || !TestNotNull(TEXT("The Equal node is loaded"), LoadedEqualNode))
	{
		return false;
	}
	check(LoadedAndNode && LoadedEqualNode);

	TestEqual(TEXT("The added input is loaded"), LoadedAndNode->GetNumOperands(), 3);
	TestTrue(TEXT("The AND pins are loaded"), GetInputPinLabels(LoadedAndNode) == TArray<FString>{ TEXT("A"), TEXT("B"), TEXT("C") });
	TestTrue(TEXT("Every input container is loaded"), !LoadedAndNode->GetOperandContainers().Contains(nullptr));
	TestEqual(TEXT("Input A's value is loaded"), LoadedAndNode->GetOperandValue(0), FString(TEXT("true")));
	TestTrue(TEXT("Input B's connection is loaded"), IsConnectedTo(LoadedAndNode, "B", LoadedEqualNode));
	TestTrue(TEXT("Input C's connection is loaded"), LoadedAndNode->GetInputPin("C")->IsConnected());
	TestEqual(TEXT("The Equal node's data type is loaded"), LoadedEqualNode->GetDataType(), EMovieGraphValueType::Enum);
	TestTrue(TEXT("The Equal node's enum is loaded"), LoadedEqualNode->GetDataTypeObject() == StaticEnum<EMovieGraphBranchRestriction>());
	TestEqual(TEXT("The Equal node's values are loaded"), LoadedEqualNode->GetOperandValue(1), FString(TEXT("RenderLayer")));
	TestTrue(TEXT("The Equal node's options are loaded"), LoadedEqualNode->bCaseSensitive);

	FMovieGraphTraversalContext LoadedContext;
	LoadedContext.RootGraph = LoadedGraph;
	TestFollowedBranch(*this, TEXT("After loading"), LoadedGraph, LoadedContext, EFollowedBranch::True);
	LoadedEqualNode->SetOperandValue(1, TEXT("Globals"));
	TestFollowedBranch(*this, TEXT("After loading and changing an input"), LoadedGraph, LoadedContext, EFollowedBranch::False);

	return true;
}

namespace
{
struct FOperatorRenderResult
{
	bool bFinished = false;
	bool bSuccess = false;
	TArray<FString> Files;
};

/** Waits for the editor-world render, then checks that only the image format the operator chose was written. */
class FWaitForOperatorRender final : public IAutomationLatentCommand
{
public:
	FWaitForOperatorRender(FAutomationTestBase* InTest, UMovieGraphPipeline* InPipeline, TSharedRef<FOperatorRenderResult> InResult, const FString& InOutputDirectory)
		: Test(InTest), Pipeline(InPipeline), Result(InResult), OutputDirectory(InOutputDirectory), StartTime(FPlatformTime::Seconds())
	{
	}

	virtual bool Update() override
	{
		if (!Result->bFinished && ((FPlatformTime::Seconds() - StartTime) < 120.0))
		{
			return false;
		}

		if (!Result->bFinished)
		{
			Test->AddError(TEXT("The editor-world render did not complete within 120 seconds."));
			Pipeline->Shutdown(true);
			return true;
		}

		Test->TestTrue(TEXT("The render completed successfully"), Result->bSuccess);
		Test->TestEqual(TEXT("One still was rendered"), Result->Files.Num(), 1);
		for (const FString& File : Result->Files)
		{
			Test->TestTrue(FString::Printf(TEXT("'%s' was written by the JPG output that the operator chose"), *File), File.EndsWith(TEXT(".jpeg"), ESearchCase::IgnoreCase) || File.EndsWith(TEXT(".jpg"), ESearchCase::IgnoreCase));
			Test->TestTrue(FString::Printf(TEXT("'%s' exists and contains data"), *File), IFileManager::Get().FileSize(*File) > 0);
		}

		IFileManager::Get().DeleteDirectory(*OutputDirectory, false, true);
		return true;
	}

private:
	FAutomationTestBase* Test;
	TStrongObjectPtr<UMovieGraphPipeline> Pipeline;
	TSharedRef<FOperatorRenderResult> Result;
	FString OutputDirectory;
	double StartTime;
};
}

/**
 * 1) In a render layer, put a Branch between a PNG output and a JPG output, driven by NOT(Contains(Shot, "_fx")), with Shot = "sh010_fx"
 * 2) Render a 64x64 still of the editor world
 * 3) Verify only a JPG was written (the operator's result is false)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphOperatorRenderTest, "VirtualProduction.MovieGraph.Operators.RenderThroughOperator", OperatorTestFlags);
bool FMovieGraphOperatorRenderTest::RunTest(const FString& Parameters)
{
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World || GEditor->PlayWorld)
	{
		AddError(TEXT("This test requires an idle editor world."));
		return false;
	}

	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("Skipped: this test renders frames and requires a renderer."));
		return true;
	}

	UMovieGraphConfig* Graph = NewObject<UMovieGraphConfig>();
	UMovieGraphOutput* LayerOutput = Graph->AddOutput();
	UMovieGraphRenderLayerNode* LayerNode = Graph->ConstructRuntimeNode<UMovieGraphRenderLayerNode>();
	UMovieGraphBranchNode* BranchNode = Graph->ConstructRuntimeNode<UMovieGraphBranchNode>();
	UMovieGraphDeferredRenderPassNode* PngRenderer = Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphImageSequenceOutputNode_PNG* PngImages = Graph->ConstructRuntimeNode<UMovieGraphImageSequenceOutputNode_PNG>();
	UMovieGraphDeferredRenderPassNode* JpgRenderer = Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphImageSequenceOutputNode_JPG* JpgImages = Graph->ConstructRuntimeNode<UMovieGraphImageSequenceOutputNode_JPG>();
	UMovieGraphStringOperatorNode* ContainsNode = Graph->ConstructRuntimeNode<UMovieGraphStringContainsNode>();
	UMovieGraphNotNode* NotNode = Graph->ConstructRuntimeNode<UMovieGraphNotNode>();
	UMovieGraphGlobalOutputSettingNode* OutputSettings = Graph->ConstructRuntimeNode<UMovieGraphGlobalOutputSettingNode>();
	UMovieGraphWarmUpSettingNode* WarmUp = Graph->ConstructRuntimeNode<UMovieGraphWarmUpSettingNode>();
	UMovieGraphSamplingMethodNode* Sampling = Graph->ConstructRuntimeNode<UMovieGraphSamplingMethodNode>();
	UMovieGraphVariable* ShotVariable = AddVariable(Graph, "Shot", EMovieGraphValueType::String, TEXT("sh010_fx"));
	if (!LayerOutput || !LayerNode || !BranchNode || !PngRenderer || !PngImages || !JpgRenderer || !JpgImages || !ContainsNode || !NotNode || !OutputSettings || !WarmUp || !Sampling || !ShotVariable)
	{
		AddError(TEXT("Unable to create the graph and its nodes."));
		return false;
	}

	Graph->AddLabeledEdge(PngRenderer, NAME_None, PngImages, NAME_None);
	Graph->AddLabeledEdge(PngImages, NAME_None, BranchNode, "True");
	Graph->AddLabeledEdge(JpgRenderer, NAME_None, JpgImages, NAME_None);
	Graph->AddLabeledEdge(JpgImages, NAME_None, BranchNode, "False");
	Graph->AddLabeledEdge(BranchNode, NAME_None, LayerNode, NAME_None);
	Graph->AddLabeledEdge(LayerNode, NAME_None, Graph->GetOutputNode(), FName(LayerOutput->GetMemberName()));

	ConnectVariable(Graph, ShotVariable, ContainsNode, "String");
	ContainsNode->SetOperandValue(1, TEXT("_fx"));
	Graph->AddLabeledEdge(ContainsNode, UMovieGraphOperatorNode::ResultPinName, NotNode, "A");
	Graph->AddLabeledEdge(NotNode, UMovieGraphOperatorNode::ResultPinName, BranchNode, ConditionPinName);

	OutputSettings->bOverride_OutputResolution = true;
	OutputSettings->OutputResolution = FMovieGraphNamedResolution(FMovieGraphNamedResolution::CustomEntryName, FIntPoint(64, 64), FString());
	OutputSettings->bOverride_OutputDirectory = true;
	OutputSettings->OutputDirectory.Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation/OperatorRender"), FGuid::NewGuid().ToString());
	WarmUp->bOverride_NumWarmUpFrames = true;
	WarmUp->NumWarmUpFrames = 0;
	WarmUp->bOverride_bEmulateMotionBlur = true;
	WarmUp->bEmulateMotionBlur = false;
	Graph->AddLabeledEdge(WarmUp, NAME_None, Sampling, NAME_None);
	Graph->AddLabeledEdge(Sampling, NAME_None, OutputSettings, NAME_None);
	Graph->AddLabeledEdge(OutputSettings, NAME_None, Graph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);

	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.Cameras.SetNum(1);
	Settings.CameraNames = { TEXT("OperatorCamera") };
	Settings.Cameras[0].bUseCameraManagerPostProcess = false;
	Settings.Cameras[0].ViewInfo.Location = FVector(0.0, 0.0, 100.0);
	DataSource->Configure(Settings);

	TSharedRef<FOperatorRenderResult> Result = MakeShared<FOperatorRenderResult>();
	Pipeline->OnMoviePipelineWorkFinished().AddLambda([Result](FMoviePipelineOutputData InData)
	{
		Result->bFinished = true;
		Result->bSuccess = InData.bSuccess;
		for (const FMovieGraphRenderOutputData& Shot : InData.GraphData)
		{
			for (const TPair<FMovieGraphRenderDataIdentifier, FMovieGraphRenderLayerOutputData>& Layer : Shot.RenderLayerData)
			{
				Result->Files.Append(Layer.Value.FilePaths);
			}
		}
	});

	FMovieGraphInitConfig InitConfig;
	InitConfig.bRenderEditorWorld = true;
	InitConfig.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, InitConfig);

	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FWaitForOperatorRender>(this, Pipeline, Result, OutputSettings->OutputDirectory.Path));
	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
