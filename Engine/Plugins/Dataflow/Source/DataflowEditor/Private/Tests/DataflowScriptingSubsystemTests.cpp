// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Dataflow/DataflowScriptingSubsystem.h"
#include "AssetScriptingUtils.h"
#include "Dataflow/DataflowObject.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "IAssetTools.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/Transactor.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::DataflowScripting::Tests
{
	UDataflow* CreateTransientDataflow()
	{
		return NewObject<UDataflow>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	}

	UDataflowScriptingSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UDataflowScriptingSubsystem>() : nullptr;
	}

	const FDataflowPinInfo* FindPin(const FDataflowNodeInfo& Node, const FString& PinName, const FString& Direction)
	{
		return Node.Pins.FindByPredicate([&PinName, &Direction](const FDataflowPinInfo& Pin)
		{
			return Pin.Name == PinName && Pin.Direction == Direction;
		});
	}

	const FDataflowPropertyInfo* FindProperty(const FDataflowNodeInfo& Node, const FString& PropertyName)
	{
		return Node.Properties.FindByPredicate([&PropertyName](const FDataflowPropertyInfo& Property)
		{
			return Property.Name == PropertyName;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingNodesAndLinksTest, "Plugins.Dataflow.Scripting.NodesAndLinks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingNodesAndLinksTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FDataflowNodeInfo First = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add_1"), FVector2D(0.0, 0.0));
	const FDataflowNodeInfo Second = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add_2"), FVector2D(300.0, 0.0));
	TestEqual(TEXT("A free node name is kept, suffix included"), First.Path, FString(TEXT("Add_1")));
	TestEqual(TEXT("Node type round-trips"), First.NodeType, FString(TEXT("FDataflowMathAddNode")));
	const FDataflowPinInfo* Result = FindPin(First, TEXT("Result"), TEXT("Output"));
	const FDataflowPinInfo* InputA = FindPin(Second, TEXT("A"), TEXT("Input"));
	if (!TestNotNull(TEXT("Add node has a Result output"), Result) || !TestNotNull(TEXT("Add node has an A input"), InputA))
	{
		return false;
	}

	const FDataflowNodeInfo Updated = Subsystem->SetNodeProperties(Dataflow, First.Path, { { TEXT("B"), TEXT("(Value=2.500000)") } });
	const FDataflowPropertyInfo* PropertyB = FindProperty(Updated, TEXT("B"));
	if (TestNotNull(TEXT("Add node has a B property"), PropertyB))
	{
		TestTrue(TEXT("B is set"), PropertyB->Value.Contains(TEXT("2.5")));
		TestTrue(TEXT("B is modified"), PropertyB->bIsModified);
	}
	const FDataflowPropertyInfo* PropertyA = FindProperty(Updated, TEXT("A"));
	TestTrue(TEXT("A is not modified"), PropertyA && !PropertyA->bIsModified);

	Subsystem->AddLink(Dataflow, Result->Path, InputA->Path);
	FDataflowGraphInfo Graph = Subsystem->GetGraphInfo(Dataflow, TEXT(""));
	TestEqual(TEXT("Main graph has two nodes"), Graph.Nodes.Num(), 2);
	if (TestEqual(TEXT("Main graph has one link"), Graph.Links.Num(), 1))
	{
		TestEqual(TEXT("Link output"), Graph.Links[0].OutputPinPath, FString(TEXT("Add_1.Result")));
		TestEqual(TEXT("Link input"), Graph.Links[0].InputPinPath, FString(TEXT("Add_2.A")));
	}

	Subsystem->RemoveLink(Dataflow, Result->Path, InputA->Path);
	TestEqual(TEXT("RemoveLink removes the link"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Links.Num(), 0);
	Subsystem->AddLink(Dataflow, Result->Path, InputA->Path);
	TestEqual(TEXT("RemoveAllLinks counts the links"), Subsystem->RemoveAllLinks(Dataflow, Result->Path), 1);

	Subsystem->SetNodePosition(Dataflow, Second.Path, FVector2D(500.0, 100.0));
	TestEqual(TEXT("SetNodePosition moves the node"), Subsystem->GetNodeInfo(Dataflow, Second.Path).Position, FVector2D(500.0, 100.0));

	const FDataflowNodeInfo Comment = Subsystem->AddComment(Dataflow, TEXT(""), TEXT("Sum"), FVector2D(-37.0, -53.0), FVector2D(700.0, 250.0), FLinearColor::Red);
	TestTrue(TEXT("AddComment returns a comment"), Comment.bIsComment && Comment.Comment == TEXT("Sum"));
	TestEqual(TEXT("A comment is not snapped to the grid"), Comment.Position, FVector2D(-37.0, -53.0));
	Subsystem->SetComment(Dataflow, Comment.Path, TEXT("Sums"));
	TestEqual(TEXT("SetComment changes the text"), Subsystem->GetNodeInfo(Dataflow, Comment.Path).Comment, FString(TEXT("Sums")));

	Subsystem->RemoveNodes(Dataflow, { First.Path, Comment.Path });
	Graph = Subsystem->GetGraphInfo(Dataflow, TEXT(""));
	TestEqual(TEXT("RemoveNodes removes nodes and comments"), Graph.Nodes.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingSubGraphsTest, "Plugins.Dataflow.Scripting.SubGraphs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingSubGraphsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FString SubGraph = Subsystem->AddGraph(Dataflow, TEXT("Double"), /* bIsForEach */ false);
	TestEqual(TEXT("AddGraph returns the graph path"), SubGraph, FString(TEXT("Double")));
	const FDataflowNodeInfo Input = Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowSubGraphInputNode"), TEXT("Input"), FVector2D(0.0, 0.0));
	const FDataflowNodeInfo Output = Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowSubGraphOutputNode"), TEXT("Output"), FVector2D(400.0, 0.0));
	TestEqual(TEXT("A sub-graph node path starts with the graph"), Input.Path, FString(TEXT("Double/Input")));

	const FString InputPin = Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Input"), TEXT("Value"), TEXT("double"));
	const FString OutputPin = Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Output"), TEXT("Result"), TEXT("double"));
	TestEqual(TEXT("AddGraphBinding returns the input node pin"), InputPin, FString(TEXT("Double/Input.Value")));
	TestEqual(TEXT("AddGraphBinding returns the output node pin"), OutputPin, FString(TEXT("Double/Output.Result")));
	Subsystem->AddLink(Dataflow, InputPin, OutputPin);
	TestEqual(TEXT("The sub-graph has a link"), Subsystem->GetGraphInfo(Dataflow, SubGraph).Links.Num(), 1);

	const FDataflowNodeInfo Call = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("SubGraph/Double"), TEXT(""), FVector2D(0.0, 300.0));
	TestEqual(TEXT("The call node runs the sub-graph"), Call.SubGraphPath, SubGraph);
	TestEqual(TEXT("The call node type round-trips"), Call.NodeType, FString(TEXT("SubGraph/Double")));
	TestNotNull(TEXT("The call node has the sub-graph input"), FindPin(Call, TEXT("Value"), TEXT("Input")));
	TestNotNull(TEXT("The call node has the sub-graph output"), FindPin(Call, TEXT("Result"), TEXT("Output")));

	Subsystem->SetGraphForEach(Dataflow, SubGraph, true);
	TestTrue(TEXT("SetGraphForEach"), Subsystem->GetGraphInfo(Dataflow, SubGraph).bIsForEach);

	const FString Renamed = Subsystem->RenameGraph(Dataflow, SubGraph, TEXT("Twice"));
	TestEqual(TEXT("RenameGraph returns the new path"), Renamed, FString(TEXT("Twice")));
	// The call nodes are renamed after the sub-graph
	const TArray<FDataflowNodeInfo> MainNodes = Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes;
	TestTrue(TEXT("The call node follows the rename"), MainNodes.Num() == 1 && MainNodes[0].SubGraphPath == Renamed && MainNodes[0].NodeType == TEXT("SubGraph/Twice"));

	Subsystem->RemoveGraphBinding(Dataflow, Renamed, TEXT("Result"));
	TestNull(TEXT("RemoveGraphBinding removes the pin"), FindPin(Subsystem->GetNodeInfo(Dataflow, TEXT("Twice/Output")), TEXT("Result"), TEXT("Input")));

	const FDataflowInfo Info = Subsystem->GetDataflowInfo(Dataflow);
	TestEqual(TEXT("GetDataflowInfo lists the main graph and the sub-graph"), Info.Graphs.Num(), 2);

	Subsystem->RemoveGraph(Dataflow, Renamed);
	TestEqual(TEXT("RemoveGraph"), Subsystem->GetDataflowInfo(Dataflow).Graphs.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingVariablesTest, "Plugins.Dataflow.Scripting.Variables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingVariablesTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	TestEqual(TEXT("AddVariable returns the name"), Subsystem->AddVariable(Dataflow, TEXT("Scale"), TEXT("float"), TEXT("2.5")), FString(TEXT("Scale")));
	const FString ArrayVariable = Subsystem->AddVariable(Dataflow, TEXT("Scale"), TEXT("TArray<int32>"), TEXT("(1,2,3)"));
	TestTrue(TEXT("AddVariable makes the name unique"), ArrayVariable.StartsWith(TEXT("Scale_")));
	FDataflowInfo Info = Subsystem->GetDataflowInfo(Dataflow);
	if (TestEqual(TEXT("Two variables"), Info.Variables.Num(), 2))
	{
		TestEqual(TEXT("Variable type"), Info.Variables[0].DataType, FString(TEXT("float")));
		TestTrue(TEXT("Variable value"), Info.Variables[0].DefaultValue.StartsWith(TEXT("2.5")));
		TestEqual(TEXT("Array variable type"), Info.Variables[1].DataType, FString(TEXT("TArray<int32>")));
		TestEqual(TEXT("Array variable value"), Info.Variables[1].DefaultValue, FString(TEXT("(1,2,3)")));
	}

	const FDataflowNodeInfo Reader = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("Variable/Scale"), TEXT(""), FVector2D(0.0, 0.0));
	TestEqual(TEXT("The variable node type round-trips"), Reader.NodeType, FString(TEXT("Variable/Scale")));

	TestEqual(TEXT("RenameVariable"), Subsystem->RenameVariable(Dataflow, TEXT("Scale"), TEXT("Factor")), FString(TEXT("Factor")));
	// The variable nodes are renamed after the variable
	const TArray<FDataflowNodeInfo> Nodes = Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes;
	TestTrue(TEXT("The variable node follows the rename"), Nodes.Num() == 1 && Nodes[0].NodeType == TEXT("Variable/Factor"));

	Subsystem->SetVariableDataType(Dataflow, TEXT("Factor"), TEXT("double"));
	Subsystem->SetVariableDefaultValue(Dataflow, TEXT("Factor"), TEXT("4.0"));
	Info = Subsystem->GetDataflowInfo(Dataflow);
	TestEqual(TEXT("SetVariableDataType"), Info.Variables[0].DataType, FString(TEXT("double")));
	TestTrue(TEXT("SetVariableDefaultValue"), Info.Variables[0].DefaultValue.StartsWith(TEXT("4.0")));

	Subsystem->RemoveVariable(Dataflow, ArrayVariable);
	TestEqual(TEXT("RemoveVariable"), Subsystem->GetDataflowInfo(Dataflow).Variables.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingUndoTest, "Plugins.Dataflow.Scripting.Undo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Transaction buffer"), GEditor->Trans.Get()))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FDataflowNodeInfo First = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("First"), FVector2D(0.0, 0.0));
	const FDataflowNodeInfo Second = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Second"), FVector2D(300.0, 0.0));
	Subsystem->AddLink(Dataflow, TEXT("First.Result"), TEXT("Second.A"));
	TestEqual(TEXT("Linked"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Links.Num(), 1);

	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the link"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Links.Num(), 0);
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the second node"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes.Num(), 1);
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo restores the second node"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingUndoMembersTest, "Plugins.Dataflow.Scripting.UndoMembers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingUndoMembersTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Transaction buffer"), GEditor->Trans.Get()))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	// a barrier keeps each UndoTransaction below on our own edits, where Reset would throw away
	// whatever history the editor session already had
	GEditor->Trans->SetUndoBarrier();
	ON_SCOPE_EXIT
	{
		GEditor->Trans->RemoveUndoBarrier();
	};

	// deleting a variable has to record an entry that brings it back with its value
	Subsystem->AddVariable(Dataflow, TEXT("Scale"), TEXT("float"), TEXT("2.0"));
	Subsystem->RemoveVariable(Dataflow, TEXT("Scale"));
	TestEqual(TEXT("RemoveVariable removes the variable"), Subsystem->GetDataflowInfo(Dataflow).Variables.Num(), 0);

	GEditor->UndoTransaction();
	FDataflowInfo Info = Subsystem->GetDataflowInfo(Dataflow);
	if (TestEqual(TEXT("Undo restores the deleted variable"), Info.Variables.Num(), 1))
	{
		TestEqual(TEXT("Undo restores the variable name"), Info.Variables[0].Name, FString(TEXT("Scale")));
		float RestoredValue = 0.0f;
		LexFromString(RestoredValue, *Info.Variables[0].DefaultValue);
		TestEqual(TEXT("Undo restores the variable value"), RestoredValue, 2.0f);
	}

	// undoing the add removes the variable, it does not just reset its value
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo of the add removes the variable"), Subsystem->GetDataflowInfo(Dataflow).Variables.Num(), 0);

	// an empty sub-graph records an entry even though it has no node to modify
	const FString Empty = Subsystem->AddGraph(Dataflow, TEXT("Empty"), /* bIsForEach */ false);
	Subsystem->RemoveGraph(Dataflow, Empty);
	TestEqual(TEXT("RemoveGraph removes the empty sub-graph"), Subsystem->GetDataflowInfo(Dataflow).Graphs.Num(), 1);
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores the empty sub-graph"), Subsystem->GetDataflowInfo(Dataflow).Graphs.Num(), 2);

	// and a sub-graph that has nodes comes back with them
	const FString WithNodes = Subsystem->AddGraph(Dataflow, TEXT("WithNodes"), /* bIsForEach */ false);
	Subsystem->AddNode(Dataflow, WithNodes, TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 0.0));
	Subsystem->RemoveGraph(Dataflow, WithNodes);
	TestEqual(TEXT("RemoveGraph removes the sub-graph"), Subsystem->GetDataflowInfo(Dataflow).Graphs.Num(), 2);

	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores the sub-graph"), Subsystem->GetDataflowInfo(Dataflow).Graphs.Num(), 3);
	TestEqual(TEXT("Undo restores the sub-graph nodes"), Subsystem->GetGraphInfo(Dataflow, WithNodes).Nodes.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingErrorsTest, "Plugins.Dataflow.Scripting.Errors", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingErrorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 0.0));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowReRouteNode"), TEXT("ReRoute"), FVector2D(0.0, 0.0));
	Subsystem->AddVariable(Dataflow, TEXT("Name"), TEXT("FName"), TEXT(""));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Dataflow]"));
	Subsystem->GetGraphInfo(nullptr, TEXT(""));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath]"));
	TestNull(TEXT("CreateDataflow rejects an invalid path"), Subsystem->CreateDataflow(TEXT("NotAPath")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetClass]"));
	TestNull(TEXT("CreateAssetWithDataflow rejects a class without a Dataflow"), Subsystem->CreateAssetWithDataflow(UDataflow::StaticClass(), TEXT("/Game/Unused"), TEXT("")));

	AddExpectedErrorPlain(TEXT("[NotFound:GraphPath]"));
	Subsystem->GetGraphInfo(Dataflow, TEXT("Missing"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphPath]"));
	Subsystem->AddGraphBinding(Dataflow, TEXT(""), TEXT("Input"), TEXT("Value"), TEXT("float"));

	AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FNotADataflowNode"), TEXT(""), FVector2D::ZeroVector);

	AddExpectedErrorPlain(TEXT("[NotFound:NodePath]"));
	Subsystem->GetNodeInfo(Dataflow, TEXT("Missing"));

	AddExpectedErrorPlain(TEXT("[NotFound:Missing]"));
	Subsystem->SetNodeProperties(Dataflow, TEXT("Add"), { { TEXT("Missing"), TEXT("1") } });

	AddExpectedErrorPlain(TEXT("[InvalidArgument:A]"));
	Subsystem->SetNodeProperties(Dataflow, TEXT("Add"), { { TEXT("A"), TEXT("(Value=") } });

	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath]"));
	Subsystem->AddLink(Dataflow, TEXT("Add.Missing"), TEXT("ReRoute.Value"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:OutputPinPath]"));
	Subsystem->AddLink(Dataflow, TEXT("Add.A"), TEXT("ReRoute.Value"));

	AddExpectedErrorPlain(TEXT("[NotFound:InputPinPath]"));
	Subsystem->RemoveLink(Dataflow, TEXT("Add.Result"), TEXT("ReRoute.Value"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodePath]"));
	Subsystem->AddNodePins(Dataflow, TEXT("Add"), 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:TargetNodePath]"));
	Subsystem->AddLinkWithNewPin(Dataflow, TEXT("Add.Result"), TEXT("ReRoute"));

	AddExpectedErrorPlain(TEXT("[NotFound:FunctionName]"));
	Subsystem->ExecuteNodeFunction(Dataflow, TEXT("Add"), TEXT("Missing"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataType]"));
	Subsystem->AddVariable(Dataflow, TEXT("Bad"), TEXT("NotAType"), TEXT(""));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DefaultValue]"));
	Subsystem->AddVariable(Dataflow, TEXT("Bad"), TEXT("int32"), TEXT("NotAnInteger"));

	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"));
	Subsystem->RemoveVariable(Dataflow, TEXT("Missing"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameVariable(Dataflow, TEXT("Name"), TEXT(""));

	// None used to be accepted here and crashed the editor when the transaction serialized the variable bag
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameVariable(Dataflow, TEXT("Name"), TEXT("None"));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameVariable(Dataflow, TEXT("Name"), TEXT("Not Valid"));

	const FDataflowInfo Info = Subsystem->GetDataflowInfo(Dataflow);
	if (TestEqual(TEXT("Failed calls change nothing"), Info.Variables.Num(), 1))
	{
		TestEqual(TEXT("A refused rename leaves the variable name alone"), Info.Variables[0].Name, FString(TEXT("Name")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingNodeTypesAndTemplatesTest, "Plugins.Dataflow.Scripting.NodeTypesAndTemplates", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingNodeTypesAndTemplatesTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	const FDataflowNodeTypeInfo AddType = Subsystem->GetNodeTypeInfo(TEXT("FDataflowMathAddNode"));
	TestEqual(TEXT("GetNodeTypeInfo returns the type"), AddType.NodeType, FString(TEXT("FDataflowMathAddNode")));
	TestFalse(TEXT("GetNodeTypeInfo tells a node type without added pins"), AddType.bCanAddPins);
	TestTrue(TEXT("GetNodeTypeInfo tells a node type that can have pins added"), Subsystem->GetNodeTypeInfo(TEXT("FDataflowSelectNode")).bCanAddPins);
	TestTrue(TEXT("GetNodeTypeInfo lists the pins"), AddType.Pins.ContainsByPredicate([](const FDataflowPinInfo& Pin) { return Pin.Name == TEXT("Result") && Pin.Direction == TEXT("Output"); }));
	TestTrue(TEXT("GetNodeTypeInfo lists the properties"), AddType.Properties.ContainsByPredicate([](const FDataflowPropertyInfo& Property) { return Property.Name == TEXT("A"); }));

	AddExpectedErrorPlain(TEXT("[NotFound:NodeType]"));
	TestTrue(TEXT("GetNodeTypeInfo raises for an unknown type"), Subsystem->GetNodeTypeInfo(TEXT("FNotADataflowNode")).NodeType.IsEmpty());

	// Sub-graph calls and variable getters are only added as SubGraph/<Name> and Variable/<Name>, which tell what they call or read.
	UDataflow* Dataflow = CreateTransientDataflow();
	const TArray<FDataflowNodeTypeInfo> NodeTypes = Subsystem->ListNodeTypes(Dataflow, FString());
	TestFalse(TEXT("ListNodeTypes lists sub-graph calls by sub-graph only"), NodeTypes.ContainsByPredicate([](const FDataflowNodeTypeInfo& NodeType) { return NodeType.NodeType == TEXT("FDataflowCallSubGraphNode"); }));
	TestFalse(TEXT("ListNodeTypes lists variable getters by variable only"), NodeTypes.ContainsByPredicate([](const FDataflowNodeTypeInfo& NodeType) { return NodeType.NodeType == TEXT("FGetDataflowVariableNode"); }));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] 'FDataflowCallSubGraphNode' nodes are added as 'SubGraph/<Name>'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowCallSubGraphNode"), TEXT(""), FVector2D::ZeroVector);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodeType] 'FGetDataflowVariableNode' nodes are added as 'Variable/<Name>'"), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FGetDataflowVariableNode"), TEXT(""), FVector2D::ZeroVector);
	TestEqual(TEXT("A refused node type adds nothing"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes.Num(), 0);

	// An asset generated by a Dataflow graph, given an empty graph then a template
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	const UDataflow* EmptyGraph = Subsystem->SetDataflowFromTemplate(Asset, TEXT(""));
	if (TestNotNull(TEXT("SetDataflowFromTemplate gives an empty graph"), EmptyGraph))
	{
		TestTrue(TEXT("GetDataflowFromAsset returns it"), Subsystem->GetDataflowFromAsset(Asset) == EmptyGraph);
		TestTrue(TEXT("The graph is embedded"), EmptyGraph->GetOuter() == Asset);
	}
	const TArray<FDataflowTemplateInfo> Templates = Subsystem->ListDataflowTemplates(UGeometryCollection::StaticClass());
	if (!Templates.IsEmpty())
	{
		UDataflow* TemplateGraph = Subsystem->SetDataflowFromTemplate(Asset, Templates[0].TemplatePath);
		TestTrue(TEXT("SetDataflowFromTemplate copies the template"), TemplateGraph && TemplateGraph != EmptyGraph && Subsystem->GetGraphInfo(TemplateGraph, TEXT("")).Nodes.Num() > 0);
	}
	else
	{
		AddInfo(TEXT("No geometry collection template is registered (GeometryCollectionPlugin disabled): template copy not tested."));
	}

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Asset]"));
	TestNull(TEXT("SetDataflowFromTemplate raises for an asset without a Dataflow graph"), Subsystem->SetDataflowFromTemplate(CreateTransientDataflow(), TEXT("")));
	AddExpectedErrorPlain(TEXT("[NotFound:TemplatePath]"));
	TestNull(TEXT("SetDataflowFromTemplate raises for a missing template"), Subsystem->SetDataflowFromTemplate(Asset, TEXT("/Game/NoSuchTemplate")));
	return true;
}

// UDataflowEditorBlueprintLibrary calls the subsystem for the functions they share
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingCommentStyleTest, "Plugins.Dataflow.Scripting.CommentStyle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingCommentStyleTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FDataflowNodeInfo Comment = Subsystem->AddComment(Dataflow, TEXT(""), TEXT("Title"), FVector2D(0.0, 0.0), FVector2D(400.0, 200.0), FLinearColor::White);
	TestEqual(TEXT("A new comment has the default font size"), Comment.CommentFontSize, 18);
	Subsystem->SetCommentStyle(Dataflow, Comment.Path, FLinearColor::Red, 32, true, true, false);
	const FDataflowNodeInfo Styled = Subsystem->GetNodeInfo(Dataflow, Comment.Path);
	TestEqual(TEXT("SetCommentStyle sets the font size"), Styled.CommentFontSize, 32);
	TestEqual(TEXT("SetCommentStyle sets the color"), Styled.CommentColor, FLinearColor::Red);
	TestTrue(TEXT("SetCommentStyle sets the bubble"), Styled.bCommentShowBubble && Styled.bCommentColorBubble);
	TestFalse(TEXT("SetCommentStyle sets the move mode"), Styled.bCommentMovesNodes);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:FontSize]"));
	Subsystem->SetCommentStyle(Dataflow, Comment.Path, FLinearColor::Red, 0, true, true, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingInstanceTest, "Plugins.Dataflow.Scripting.Instance", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingInstanceTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UDataflow* Dataflow = Subsystem->SetDataflowFromTemplate(Asset, TEXT(""));
	if (!TestNotNull(TEXT("The asset has a Dataflow graph"), Dataflow))
	{
		return false;
	}
	Subsystem->AddVariable(Dataflow, TEXT("Scale"), TEXT("float"), TEXT("1.0"));

	Subsystem->SetVariableOverride(Asset, TEXT("Scale"), TEXT("2.5"));
	FDataflowInstanceInfo Info = Subsystem->GetDataflowInstanceInfo(Asset);
	if (TestEqual(TEXT("SetVariableOverride overrides the variable"), Info.VariableOverrides.Num(), 1))
	{
		TestEqual(TEXT("Override name"), Info.VariableOverrides[0].Name, FString(TEXT("Scale")));
		TestTrue(TEXT("Override value"), Info.VariableOverrides[0].Value.StartsWith(TEXT("2.5")));
	}
	Subsystem->ClearVariableOverride(Asset, TEXT("Scale"));
	TestEqual(TEXT("ClearVariableOverride"), Subsystem->GetDataflowInstanceInfo(Asset).VariableOverrides.Num(), 0);

	// A float imports any text (as 0), an integer does not
	Subsystem->AddVariable(Dataflow, TEXT("Count"), TEXT("int32"), TEXT("1"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] 'NotAnInteger'"));
	Subsystem->SetVariableOverride(Asset, TEXT("Count"), TEXT("NotAnInteger"));
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"));
	Subsystem->SetVariableOverride(Asset, TEXT("Missing"), TEXT("1.0"));

	// An array value that fails to import part way changes nothing
	Subsystem->AddVariable(Dataflow, TEXT("Counts"), TEXT("TArray<int32>"), TEXT("(1,2,3)"));
	Subsystem->SetVariableOverride(Asset, TEXT("Counts"), TEXT("(4,5)"));
	const auto GetCountsOverride = [Subsystem, Asset]()
	{
		const FDataflowInstanceInfo CountsInfo = Subsystem->GetDataflowInstanceInfo(Asset);
		const FDataflowOverrideInfo* Override = CountsInfo.VariableOverrides.FindByPredicate([](const FDataflowOverrideInfo& Variable) { return Variable.Name == TEXT("Counts"); });
		return Override ? Override->Value : FString();
	};
	const FString CountsOverride = GetCountsOverride();
	TestFalse(TEXT("SetVariableOverride overrides an array variable"), CountsOverride.IsEmpty());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Value] '(7,NotAnInteger)'"));
	Subsystem->SetVariableOverride(Asset, TEXT("Counts"), TEXT("(7,NotAnInteger)"));
	TestEqual(TEXT("SetVariableOverride keeps the override for an invalid value"), GetCountsOverride(), CountsOverride);
AddExpectedErrorPlain(TEXT("[NotFound:NodeName]"));
	Subsystem->SetDataflowTerminal(Asset, TEXT("Missing"));
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"));
	Subsystem->SetPreviewVariable(Asset, TEXT("SkeletalMesh"), TEXT("None"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Asset]"));
	Subsystem->GetDataflowInstanceInfo(Dataflow);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BlueprintClass]"));
	Subsystem->SetPreviewBlueprint(Dataflow, UDataflow::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingPinTypeTest, "Plugins.Dataflow.Scripting.PinType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingPinTypeTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Transaction buffer"), GEditor->Trans.Get()))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	const auto GetResultType = [Subsystem, Dataflow]()
	{
		const FDataflowNodeInfo Node = Subsystem->GetNodeInfo(Dataflow, TEXT("Add"));
		const FDataflowPinInfo* Result = Node.Pins.FindByPredicate([](const FDataflowPinInfo& Pin) { return Pin.Name == TEXT("Result") && Pin.Direction == TEXT("Output"); });
		return Result ? Result->DataType : FString();
	};

	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 0.0));
	TestEqual(TEXT("A new math node outputs a float"), GetResultType(), FString(TEXT("float")));
	Subsystem->SetPinType(Dataflow, TEXT("Add.Result"), TEXT("int32"));
	TestEqual(TEXT("SetPinType sets the type"), GetResultType(), FString(TEXT("int32")));
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores the type"), GetResultType(), FString(TEXT("float")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataType]"));
	Subsystem->SetPinType(Dataflow, TEXT("Add.Result"), TEXT("FString"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
	Subsystem->SetPinType(Dataflow, TEXT("Add.A"), TEXT("int32"));

	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Next"), FVector2D(300.0, 0.0));
	Subsystem->AddLink(Dataflow, TEXT("Add.Result"), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
	Subsystem->SetPinType(Dataflow, TEXT("Add.Result"), TEXT("int32"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingPinPathsTest, "Plugins.Dataflow.Scripting.PinPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingPinPathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 0.0));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Next"), FVector2D(300.0, 0.0));
	const FDataflowNodeInfo Dotted = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("My.Add"), FVector2D(0.0, 300.0));
	TestEqual(TEXT("A node name can contain a dot"), Dotted.Path, FString(TEXT("My.Add")));

	// Malformed splits must raise, not hang: a trailing "." is the case FString::Find cannot step past
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No pin 'Add.'."));
	Subsystem->AddLink(Dataflow, TEXT("Add."), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No node for pin '.'."));
	Subsystem->AddLink(Dataflow, TEXT("."), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No pin 'Add..'."));
	Subsystem->AddLink(Dataflow, TEXT("Add.."), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No pin 'Add.Result.'."));
	Subsystem->AddLink(Dataflow, TEXT("Add.Result."), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No pin 'My.Add.'."));
	Subsystem->AddLink(Dataflow, TEXT("My.Add."), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:InputPinPath] No pin 'Next.'."));
	Subsystem->AddLink(Dataflow, TEXT("Add.Result"), TEXT("Next."));
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath] No node for pin ''."));
	Subsystem->RemoveLink(Dataflow, TEXT(""), TEXT("Next.A"));
	AddExpectedErrorPlain(TEXT("[NotFound:SourcePinPath] No pin 'Add.'."));
	Subsystem->AddLinkWithNewPin(Dataflow, TEXT("Add."), TEXT("Next"));
	AddExpectedErrorPlain(TEXT("[NotFound:PinPath] No node for pin '.Result'."));
	Subsystem->RemoveAllLinks(Dataflow, TEXT(".Result"));
	AddExpectedErrorPlain(TEXT("[NotFound:PinPath] No node for pin '..'."));
	Subsystem->SetPinType(Dataflow, TEXT(".."), TEXT("int32"));
	TestEqual(TEXT("Failed calls add no link"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Links.Num(), 0);

	Subsystem->AddLink(Dataflow, TEXT("My.Add.Result"), TEXT("Next.A"));
	FDataflowGraphInfo Graph = Subsystem->GetGraphInfo(Dataflow, TEXT(""));
	if (TestEqual(TEXT("A pin of a node with a dot in its name resolves"), Graph.Links.Num(), 1))
	{
		TestEqual(TEXT("Link output"), Graph.Links[0].OutputPinPath, FString(TEXT("My.Add.Result")));
		TestEqual(TEXT("Link input"), Graph.Links[0].InputPinPath, FString(TEXT("Next.A")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingVirtualPathsTest, "Plugins.Dataflow.Scripting.VirtualPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingVirtualPathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	const FString VirtualPackagePath = AssetScriptingUtils::ConvertToVirtualPath(TEXT("/Engine/BasicShapes/Cube"));

	// Values take and return virtual paths, as asset arguments do (they differ from internal paths in UEFN)
	Subsystem->AddVariable(Dataflow, TEXT("Mesh"), TEXT("TObjectPtr<UStaticMesh>"), VirtualPackagePath + TEXT(".Cube"));
	const FDataflowInfo Info = Subsystem->GetDataflowInfo(Dataflow);
	if (TestEqual(TEXT("AddVariable takes a virtual path in its value"), Info.Variables.Num(), 1))
	{
		TestTrue(TEXT("Values return virtual paths"), Info.Variables[0].DefaultValue.Contains(VirtualPackagePath + TEXT(".Cube")));
		Subsystem->SetVariableDefaultValue(Dataflow, TEXT("Mesh"), Info.Variables[0].DefaultValue);
		TestEqual(TEXT("A returned value imports back"), Subsystem->GetDataflowInfo(Dataflow).Variables[0].DefaultValue, Info.Variables[0].DefaultValue);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingRenameTest, "Plugins.Dataflow.Scripting.Rename", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingRenameTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Transaction buffer"), GEditor->Trans.Get()))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	const auto HasLink = [Subsystem, Dataflow](const FString& GraphPath, const FString& OutputPinPath, const FString& InputPinPath)
	{
		return Subsystem->GetGraphInfo(Dataflow, GraphPath).Links.ContainsByPredicate([&OutputPinPath, &InputPinPath](const FDataflowLinkInfo& Link)
		{
			return Link.OutputPinPath == OutputPinPath && Link.InputPinPath == InputPinPath;
		});
	};

	// Nodes
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("First"), FVector2D(0.0, 0.0));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Second"), FVector2D(300.0, 0.0));
	Subsystem->AddLink(Dataflow, TEXT("First.Result"), TEXT("Second.A"));
	TestEqual(TEXT("RenameNode returns the new path"), Subsystem->RenameNode(Dataflow, TEXT("First"), TEXT("Renamed")), FString(TEXT("Renamed")));
	TestTrue(TEXT("A renamed node keeps its links"), HasLink(TEXT(""), TEXT("Renamed.Result"), TEXT("Second.A")));
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores the node name"), HasLink(TEXT(""), TEXT("First.Result"), TEXT("Second.A")));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameNode(Dataflow, TEXT("First"), TEXT("Second"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameNode(Dataflow, TEXT("First"), TEXT(""));

	// Sub-graph bindings
	const FString SubGraph = Subsystem->AddGraph(Dataflow, TEXT("Sub"), /* bIsForEach */ false);
	Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowSubGraphInputNode"), TEXT("Input"), FVector2D(0.0, 0.0));
	Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowMathAddNode"), TEXT("Inner"), FVector2D(300.0, 0.0));
	Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Input"), TEXT("Value"), TEXT("float"));
	Subsystem->AddLink(Dataflow, TEXT("Sub/Input.Value"), TEXT("Sub/Inner.A"));
	const FDataflowNodeInfo Call = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("SubGraph/Sub"), TEXT("Call"), FVector2D(0.0, 300.0));
	Subsystem->AddLink(Dataflow, TEXT("Second.Result"), Call.Path + TEXT(".Value"));

	TestEqual(TEXT("RenameGraphBinding returns the pin path"), Subsystem->RenameGraphBinding(Dataflow, SubGraph, TEXT("Value"), TEXT("Scale")), FString(TEXT("Sub/Input.Scale")));
	TestTrue(TEXT("A renamed binding keeps its links in the sub-graph"), HasLink(SubGraph, TEXT("Sub/Input.Scale"), TEXT("Sub/Inner.A")));
	TestTrue(TEXT("A renamed binding keeps its links on the nodes running the sub-graph"), HasLink(TEXT(""), TEXT("Second.Result"), Call.Path + TEXT(".Scale")));

	// The graph logs the links a type change drops
	AddExpectedErrorPlain(TEXT("incompatible types"), EAutomationExpectedErrorFlags::Contains, 0);
	Subsystem->SetGraphBindingDataType(Dataflow, SubGraph, TEXT("Scale"), TEXT("int32"));
	const FDataflowNodeInfo InputNode = Subsystem->GetNodeInfo(Dataflow, TEXT("Sub/Input"));
	const FDataflowPinInfo* ScalePin = FindPin(InputNode, TEXT("Scale"), TEXT("Output"));
	TestEqual(TEXT("SetGraphBindingDataType sets the pin type"), ScalePin ? ScalePin->DataType : FString(), FString(TEXT("int32")));
	TestTrue(TEXT("A binding keeps the links its new type allows"), HasLink(SubGraph, TEXT("Sub/Input.Scale"), TEXT("Sub/Inner.A")));
	Subsystem->SetGraphBindingDataType(Dataflow, SubGraph, TEXT("Scale"), TEXT("FString"));
	TestFalse(TEXT("A binding loses the links its new type does not allow"), HasLink(SubGraph, TEXT("Sub/Input.Scale"), TEXT("Sub/Inner.A")));
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores the binding type and its links"), HasLink(SubGraph, TEXT("Sub/Input.Scale"), TEXT("Sub/Inner.A")));

	AddExpectedErrorPlain(TEXT("[NotFound:BindingName]"));
	Subsystem->RenameGraphBinding(Dataflow, SubGraph, TEXT("Missing"), TEXT("Other"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameGraphBinding(Dataflow, SubGraph, TEXT("Scale"), TEXT("Not Valid"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DataType]"));
	Subsystem->SetGraphBindingDataType(Dataflow, SubGraph, TEXT("Scale"), TEXT("NotAType"));
	return true;
}

namespace UE::DataflowScripting::Tests
{
	/** Refuses every reference, as a UEFN project refuses e.g. free content referencing paid content. */
	class FRefuseAllReferencesFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = INVTEXT("Refused by the test filter.");
			}
			return false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingReferencesTest, "Plugins.Dataflow.Scripting.References", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const FString MeshType = TEXT("TObjectPtr<UStaticMesh>");
	const FString MeshValue = TEXT("/Engine/BasicShapes/Cube.Cube");

	// Without a filter, as in UE projects, every reference is allowed
	UDataflow* Allowed = CreateTransientDataflow();
	Subsystem->AddVariable(Allowed, TEXT("Mesh"), MeshType, MeshValue);
	TestEqual(TEXT("A variable value is set without a filter"), Subsystem->GetDataflowInfo(Allowed).Variables.Num(), 1);

	// Keep a filter a project may have registered, to restore it
	const UEditorEngine::FOnMakeAssetReferenceFilter PreviousFilter = GEditor->OnMakeAssetReferenceFilter();
	GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
	{
		return MakeShared<FRefuseAllReferencesFilter>();
	});
	ON_SCOPE_EXIT
	{
		GEditor->OnMakeAssetReferenceFilter() = PreviousFilter;
	};

	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UDataflow* Refused = Subsystem->SetDataflowFromTemplate(Asset, TEXT(""));
	if (!TestNotNull(TEXT("The asset has a Dataflow graph"), Refused))
	{
		return false;
	}
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DefaultValue]"));
	Subsystem->AddVariable(Refused, TEXT("Refused"), MeshType, MeshValue);
	TestEqual(TEXT("A variable with a refused value is not added"), Subsystem->GetDataflowInfo(Refused).Variables.Num(), 0);

	Subsystem->AddVariable(Refused, TEXT("Mesh"), MeshType, TEXT(""));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:DefaultValue]"));
	Subsystem->SetVariableDefaultValue(Refused, TEXT("Mesh"), MeshValue);
	const FDataflowInfo Info = Subsystem->GetDataflowInfo(Refused);
	TestTrue(TEXT("A refused default value is not set"), Info.Variables.Num() == 1 && !Info.Variables[0].DefaultValue.Contains(TEXT("Cube")));

	AddExpectedErrorPlain(TEXT("[InvalidArgument:Value]"));
	Subsystem->SetVariableOverride(Asset, TEXT("Mesh"), MeshValue);
	TestEqual(TEXT("A refused override is not set"), Subsystem->GetDataflowInstanceInfo(Asset).VariableOverrides.Num(), 0);

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_DataflowScriptingTest")), BPTYPE_Normal);
	FEdGraphPinType MeshPinType;
	MeshPinType.PinCategory = UEdGraphSchema_K2::PC_Object;
	MeshPinType.PinSubCategoryObject = UStaticMesh::StaticClass();
	FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("PreviewMesh"), MeshPinType);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	Subsystem->SetPreviewBlueprint(Refused, Blueprint->GeneratedClass);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Value]"));
	Subsystem->SetPreviewVariable(Asset, TEXT("PreviewMesh"), MeshValue);
	TestEqual(TEXT("A refused preview variable is not set"), Subsystem->GetDataflowInstanceInfo(Asset).PreviewVariables.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingReadOnlyTest, "Plugins.Dataflow.Scripting.ReadOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingReadOnlyTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// A real asset, which the folder permission lists apply to, unlike transient objects. Never saved, deleted at the end.
	const FString Folder = TEXT("/Game/DataflowScriptingTests");
	UObject* Asset = Subsystem->CreateAssetWithDataflow(UGeometryCollection::StaticClass(), Folder + TEXT("/GC_ScriptingTest"), TEXT(""));
	if (!TestNotNull(TEXT("CreateAssetWithDataflow creates the asset"), Asset))
	{
		return false;
	}
	static const FName PermissionOwner(TEXT("DataflowScriptingTests"));
	TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
	ON_SCOPE_EXIT
	{
		WritableFolders->RemoveDenyListItem(PermissionOwner, FName(*Folder));
		ObjectTools::ForceDeleteObjects({ Asset }, /* ShowConfirmation */ false);
	};
	TestEqual(TEXT("CreateAssetWithDataflow returns an asset of the class"), Asset->GetClass(), UGeometryCollection::StaticClass());
	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetPath]"));
	TestNull(TEXT("No asset is created over an existing one"), Subsystem->CreateAssetWithDataflow(UGeometryCollection::StaticClass(), Folder + TEXT("/GC_ScriptingTest"), TEXT("")));
	UDataflow* Dataflow = Subsystem->GetDataflowFromAsset(Asset);
	if (!TestNotNull(TEXT("The new asset has a Dataflow graph"), Dataflow))
	{
		return false;
	}

	Subsystem->AddVariable(Dataflow, TEXT("Index"), TEXT("int32"), TEXT("0"));
	const FDataflowNodeInfo VariableNode = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("Variable/Index"), TEXT("Index"), FVector2D(0.0, 0.0));
	AddExpectedErrorPlain(TEXT("[ReadOnly:VariableName]"));
	Subsystem->SetNodeProperties(Dataflow, VariableNode.Path, { { TEXT("VariableName"), TEXT("Other") } });

	WritableFolders->AddDenyListItem(PermissionOwner, FStringView(Folder));
	AddExpectedErrorPlain(TEXT("[ReadOnly:Dataflow]"));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 0.0));
	TestEqual(TEXT("A read-only asset is not edited"), Subsystem->GetGraphInfo(Dataflow, TEXT("")).Nodes.Num(), 1);
	AddExpectedErrorPlain(TEXT("[ReadOnly:AssetPath]"));
	TestNull(TEXT("No asset is created in a read-only folder"), Subsystem->CreateDataflow(Folder + TEXT("/DF_Refused")));
	WritableFolders->RemoveDenyListItem(PermissionOwner, FName(*Folder));

	// A folder hidden from the user, as UEFN hides the engine's own content
	TSharedRef<FPathPermissionList>& VisibleFolders = IAssetTools::Get().GetFolderPermissionList();
	VisibleFolders->AddDenyListItem(PermissionOwner, FStringView(Folder));
	AddExpectedErrorPlain(TEXT("[NotFound:Dataflow]"));
	Subsystem->GetDataflowInfo(Dataflow);
	VisibleFolders->RemoveDenyListItem(PermissionOwner, FName(*Folder));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingTerminalAndPreviewTest, "Plugins.Dataflow.Scripting.TerminalAndPreview", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingTerminalAndPreviewTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UDataflow* Dataflow = Subsystem->SetDataflowFromTemplate(Asset, TEXT(""));
	if (!TestNotNull(TEXT("The asset has a Dataflow graph"), Dataflow))
	{
		return false;
	}

	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FGeometryCollectionTerminalDataflowNode_v2"), TEXT("Terminal"), FVector2D(0.0, 0.0));
	Subsystem->SetDataflowTerminal(Asset, TEXT("Terminal"));
	TestEqual(TEXT("SetDataflowTerminal sets the terminal of the asset"), Subsystem->GetDataflowInstanceInfo(Asset).Terminal, FString(TEXT("Terminal")));

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_DataflowScriptingTest")), BPTYPE_Normal);
	if (!TestNotNull(TEXT("Test Blueprint"), Blueprint))
	{
		return false;
	}
	FEdGraphPinType BoolType;
	BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
	FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("bFlag"), BoolType, TEXT("false"));
	FKismetEditorUtilities::CompileBlueprint(Blueprint);

	Subsystem->SetPreviewBlueprint(Dataflow, Blueprint->GeneratedClass);
	TestTrue(TEXT("SetPreviewBlueprint sets the preview Blueprint"), Subsystem->GetDataflowInfo(Dataflow).PreviewBlueprintClass.Contains(Blueprint->GeneratedClass->GetName()));
	Subsystem->SetPreviewVariable(Asset, TEXT("bFlag"), TEXT("True"));
	const FDataflowInstanceInfo Info = Subsystem->GetDataflowInstanceInfo(Asset);
	if (TestEqual(TEXT("SetPreviewVariable sets the preview variable"), Info.PreviewVariables.Num(), 1))
	{
		TestEqual(TEXT("Preview variable name"), Info.PreviewVariables[0].Name, FString(TEXT("bFlag")));
		TestEqual(TEXT("Preview variable value"), Info.PreviewVariables[0].Value, FString(TEXT("True")));
	}
	Subsystem->ClearPreviewVariable(Asset, TEXT("bFlag"));
	TestEqual(TEXT("ClearPreviewVariable"), Subsystem->GetDataflowInstanceInfo(Asset).PreviewVariables.Num(), 0);
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->ClearPreviewVariable(Asset, TEXT("bFlag"));
	Subsystem->SetPreviewVariable(Asset, TEXT("Missing"), TEXT("True"));
	Subsystem->SetPreviewBlueprint(Dataflow, nullptr);
	TestTrue(TEXT("SetPreviewBlueprint clears the preview Blueprint"), Subsystem->GetDataflowInfo(Dataflow).PreviewBlueprintClass.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingNodeFunctionsAndNewPinsTest, "Plugins.Dataflow.Scripting.NodeFunctionsAndNewPins", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingNodeFunctionsAndNewPinsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();

	const FString Transfer = Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FTransferMeshAttributesDataflowNode"), TEXT("Transfer"), FVector2D(0.0, 0.0)).Path;
	const auto GetProxies = [Subsystem, Dataflow, &Transfer]()
	{
		const FDataflowNodeInfo Node = Subsystem->GetNodeInfo(Dataflow, Transfer);
		const FDataflowPropertyInfo* Proxies = FindProperty(Node, TEXT("AttributeProxies"));
		return Proxies ? Proxies->Value : FString();
	};
	const FString Empty = GetProxies();
	Subsystem->ExecuteNodeFunction(Dataflow, Transfer, TEXT("All"));
	TestNotEqual(TEXT("ExecuteNodeFunction runs the function"), GetProxies(), Empty);
	Subsystem->ExecuteNodeFunction(Dataflow, Transfer, TEXT("None"));
	TestEqual(TEXT("ExecuteNodeFunction runs another function"), GetProxies(), Empty);

	const FString SubGraph = Subsystem->AddGraph(Dataflow, TEXT("Sub"), /* bIsForEach */ false);
	Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowSubGraphInputNode"), TEXT("Input"), FVector2D(0.0, 0.0));
	Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowMathAddNode"), TEXT("Inner"), FVector2D(300.0, 0.0));
	const FString NewPin = Subsystem->AddLinkWithNewPin(Dataflow, TEXT("Sub/Inner.A"), TEXT("Sub/Input"));
	TestEqual(TEXT("AddLinkWithNewPin returns the new pin"), NewPin, FString(TEXT("Sub/Input.A")));
	TestTrue(TEXT("AddLinkWithNewPin links the new pin"), Subsystem->GetGraphInfo(Dataflow, SubGraph).Links.ContainsByPredicate([&NewPin](const FDataflowLinkInfo& Link)
	{
		return Link.OutputPinPath == NewPin && Link.InputPinPath == TEXT("Sub/Inner.A");
	}));

	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Outer"), FVector2D(0.0, 300.0));
	const int32 NumInputPins = Subsystem->GetNodeInfo(Dataflow, TEXT("Sub/Input")).Pins.Num();
	AddExpectedErrorPlain(TEXT("[InvalidArgument:TargetNodePath] The source pin and the target node must be in the same graph."));
	Subsystem->AddLinkWithNewPin(Dataflow, TEXT("Outer.A"), TEXT("Sub/Input"));
	TestEqual(TEXT("AddLinkWithNewPin adds no pin for a link it refuses"), Subsystem->GetNodeInfo(Dataflow, TEXT("Sub/Input")).Pins.Num(), NumInputPins);
	return true;
}

// The raise paths the other tests do not reach, one call each
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingRaisePathsTest, "Plugins.Dataflow.Scripting.RaisePaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingRaisePathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UDataflow* Dataflow = CreateTransientDataflow();
	const FString Comment = Subsystem->AddComment(Dataflow, TEXT(""), TEXT("Note"), FVector2D(0.0, 0.0), FVector2D(200.0, 100.0), FLinearColor::White).Path;
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FDataflowMathAddNode"), TEXT("Add"), FVector2D(0.0, 200.0));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("FTransferMeshAttributesDataflowNode"), TEXT("Transfer"), FVector2D(0.0, 400.0));
	Subsystem->AddVariable(Dataflow, TEXT("Text"), TEXT("FString"), TEXT(""));
	Subsystem->AddNode(Dataflow, TEXT(""), TEXT("Variable/Text"), TEXT("Text"), FVector2D(-300.0, 200.0));
	const FString SubGraph = Subsystem->AddGraph(Dataflow, TEXT("Sub"), /* bIsForEach */ false);
	Subsystem->AddNode(Dataflow, SubGraph, TEXT("FDataflowMathAddNode"), TEXT("Inner"), FVector2D(0.0, 0.0));

	// Nodes, comments and pins
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NodePath]"), EAutomationExpectedErrorFlags::Contains, 3);
	Subsystem->SetNodeProperties(Dataflow, Comment, { { TEXT("B"), TEXT("(Value=1.0)") } });
	Subsystem->SetComment(Dataflow, TEXT("Add"), TEXT("Not a comment"));
	Subsystem->RemoveNodePins(Dataflow, TEXT("Add"), 1);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Count]"));
	Subsystem->AddNodePins(Dataflow, TEXT("Add"), 0);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:PinPath]"));
	Subsystem->SetPinType(Dataflow, TEXT("Transfer.Mesh"), TEXT("int32"));

	// Links
	AddExpectedErrorPlain(TEXT("[NotFound:OutputPinPath]"));
	Subsystem->AddLink(Dataflow, TEXT("Missing.Result"), TEXT("Add.A"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:InputPinPath]"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->AddLink(Dataflow, TEXT("Add.Result"), TEXT("Sub/Inner.A"));
	Subsystem->AddLink(Dataflow, TEXT("Text.Value"), TEXT("Add.A"));

	// Sub-graphs
	AddExpectedErrorPlain(TEXT("[InvalidArgument:GraphName]"));
	Subsystem->AddGraph(Dataflow, TEXT("Not/Valid"), /* bIsForEach */ false);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:NewName]"));
	Subsystem->RenameGraph(Dataflow, SubGraph, TEXT("Add"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Direction]"));
	Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Sideways"), TEXT("Value"), TEXT("float"));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:BindingName]"));
	Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Input"), TEXT(""), TEXT("float"));
	AddExpectedErrorPlain(TEXT("[NotFound:GraphPath]"));
	Subsystem->AddGraphBinding(Dataflow, SubGraph, TEXT("Input"), TEXT("Value"), TEXT("float"));

	// Variables, templates and assets
	AddExpectedErrorPlain(TEXT("[InvalidArgument:VariableName]"));
	Subsystem->AddVariable(Dataflow, TEXT(""), TEXT("int32"), TEXT(""));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetClass]"));
	Subsystem->ListDataflowTemplates(nullptr);
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Asset]"));
	Subsystem->GetDataflowFromAsset(nullptr);
	UGeometryCollection* WithoutGraph = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	AddExpectedErrorPlain(TEXT("[NotFound:Asset]"));
	Subsystem->GetDataflowFromAsset(WithoutGraph);
	UGeometryCollection* Asset = NewObject<UGeometryCollection>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UDataflow* Embedded = Subsystem->SetDataflowFromTemplate(Asset, TEXT(""));
	Subsystem->AddVariable(Embedded, TEXT("Scale"), TEXT("float"), TEXT("1.0"));
	AddExpectedErrorPlain(TEXT("[NotFound:VariableName]"));
	Subsystem->ClearVariableOverride(Asset, TEXT("Scale"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingAttachmentsTest, "Plugins.Dataflow.Scripting.Attachments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingAttachmentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const TArray<FDataflowAssetClassInfo> Classes = Subsystem->ListDataflowAssetClasses();
	const FDataflowAssetClassInfo* GeometryCollection = Classes.FindByPredicate([](const FDataflowAssetClassInfo& Info) { return Info.Class == UGeometryCollection::StaticClass(); });
	const FDataflowAssetClassInfo* SkeletalMesh = Classes.FindByPredicate([](const FDataflowAssetClassInfo& Info) { return Info.Class == USkeletalMesh::StaticClass(); });
	TestTrue(TEXT("A class generated by a Dataflow graph is listed, and can be created"), GeometryCollection && GeometryCollection->bCanCreate);
	TestTrue(TEXT("A class a Dataflow graph is attached to is listed, and cannot be created"), SkeletalMesh && !SkeletalMesh->bCanCreate);

	// An asset without the attachment yet gets it, and then works like any other
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UDataflow* Dataflow = Subsystem->SetDataflowFromTemplate(Mesh, TEXT(""));
	if (!TestNotNull(TEXT("SetDataflowFromTemplate attaches a graph"), Dataflow))
	{
		return false;
	}
	TestEqual(TEXT("GetDataflowFromAsset returns the attached graph"), Subsystem->GetDataflowFromAsset(Mesh), Dataflow);
	Subsystem->AddVariable(Dataflow, TEXT("Scale"), TEXT("float"), TEXT("1.0"));
	Subsystem->SetVariableOverride(Mesh, TEXT("Scale"), TEXT("2.0"));
	TestEqual(TEXT("The attached graph takes variable overrides"), Subsystem->GetDataflowInstanceInfo(Mesh).VariableOverrides.Num(), 1);

	AddExpectedErrorPlain(TEXT("[InvalidArgument:AssetClass]"));
	TestNull(TEXT("CreateAssetWithDataflow refuses a class a graph is only attached to"), Subsystem->CreateAssetWithDataflow(USkeletalMesh::StaticClass(), TEXT("/Game/Unused"), TEXT("")));
	AddExpectedErrorPlain(TEXT("[InvalidArgument:Asset]"));
	Subsystem->SetDataflowFromTemplate(NewObject<UDataflow>(GetTransientPackage()), TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowScriptingToolsetTest, "Plugins.Dataflow.Scripting.Toolset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowScriptingToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowScripting::Tests;

	UDataflowScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The toolset registry asks the class default object, which must hand tool calls to the live subsystem.
	const IToolsetProvider* Provider = GetDefault<UDataflowScriptingSubsystem>();
	TestTrue(TEXT("Tools dispatch on an instance"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Tools dispatch on the live subsystem"), Provider->ResolveToolDispatchTarget(), static_cast<UObject*>(Subsystem));

	int32 NumPythonCallable = 0;
	for (TFieldIterator<UFunction> It(UDataflowScriptingSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		if (Function->HasMetaData(TEXT("PythonCallable")))
		{
			++NumPythonCallable;
			TestTrue(FString::Printf(TEXT("%s is an MCP tool with an access mode"), *Function->GetName()),
				Function->HasMetaData(TEXT("AICallable")) && Function->HasMetaData(TEXT("AIAccessMode")));
		}
	}
	TestTrue(TEXT("The subsystem has PythonCallable functions"), NumPythonCallable > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
