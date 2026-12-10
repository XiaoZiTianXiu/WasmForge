// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "DataflowAgentToolset.h"
#include "Dataflow/DataflowEdNode.h"
#include "Dataflow/DataflowNode.h"
#include "Dataflow/DataflowObject.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::DataflowAgent::Tests
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object);
		return Object;
	}

	TArray<TSharedPtr<FJsonValue>> ParseArray(const FString& Json)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Array);
		return Array;
	}
}

// The tools call UDataflowScriptingSubsystem; this checks that each one still does its job and returns the JSON it always has.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataflowAgentToolsetTest, "Plugins.Dataflow.AgentToolset.Tools", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDataflowAgentToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::DataflowAgent::Tests;

	UDataflow* Graph = NewObject<UDataflow>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);

	const TArray<TSharedPtr<FJsonValue>> NodeTypes = ParseArray(UDataflowAgentToolset::ListNodeTypes(true));
	TestTrue(TEXT("ListNodeTypes lists the Add node"), NodeTypes.ContainsByPredicate([](const TSharedPtr<FJsonValue>& Value)
	{
		return Value->AsObject()->GetStringField(TEXT("typeName")) == TEXT("FDataflowMathAddNode");
	}));
	const TSharedPtr<FJsonObject> Schema = ParseObject(UDataflowAgentToolset::GetNodeTypeSchema(TEXT("FDataflowMathAddNode")));
	TestTrue(TEXT("GetNodeTypeSchema lists the pins and properties"), Schema && Schema->GetArrayField(TEXT("outputPins")).Num() == 1 && Schema->GetArrayField(TEXT("properties")).Num() > 0);

	UDataflowEdNode* First = UDataflowAgentToolset::AddNode(Graph, TEXT("FDataflowMathAddNode"), TEXT("First"), TEXT("{\"B\": \"(Value=2.5)\"}"), 0, 0);
	UDataflowEdNode* Second = UDataflowAgentToolset::AddNode(Graph, TEXT("FDataflowMathAddNode"), TEXT("Second"), TEXT(""), 300, 0);
	if (!TestNotNull(TEXT("AddNode returns the node"), First) || !TestNotNull(TEXT("AddNode returns the second node"), Second))
	{
		return false;
	}

	UDataflowAgentToolset::ConnectNodePins(First, TEXT("Result"), Second, TEXT("A"));
	const TSharedPtr<FJsonObject> Structure = ParseObject(UDataflowAgentToolset::GetGraphStructure(Graph));
	if (TestTrue(TEXT("GetGraphStructure returns the graph"), Structure.IsValid()))
	{
		TestEqual(TEXT("GetGraphStructure lists the nodes"), Structure->GetArrayField(TEXT("nodes")).Num(), 2);
		const TArray<TSharedPtr<FJsonValue>>& Connections = Structure->GetArrayField(TEXT("connections"));
		if (TestEqual(TEXT("GetGraphStructure lists the connection"), Connections.Num(), 1))
		{
			const TSharedPtr<FJsonObject> Connection = Connections[0]->AsObject();
			TestEqual(TEXT("Connection source"), Connection->GetStringField(TEXT("fromNode")) + TEXT(".") + Connection->GetStringField(TEXT("fromPin")), FString(TEXT("First.Result")));
			TestEqual(TEXT("Connection target"), Connection->GetStringField(TEXT("toNode")) + TEXT(".") + Connection->GetStringField(TEXT("toPin")), FString(TEXT("Second.A")));
		}
	}

	UDataflowAgentToolset::UpdateNode(Second, TEXT("{\"B\": {\"Value\": 4}}"));
	const TSharedPtr<FJsonObject> SecondInfo = ParseObject(UDataflowAgentToolset::GetNodeInfo(Second));
	TestTrue(TEXT("UpdateNode takes a JSON object for a struct"), SecondInfo && SecondInfo->GetObjectField(TEXT("properties"))->GetStringField(TEXT("B")).Contains(TEXT("4.0")));
	TestTrue(TEXT("AddNode sets the properties"), ParseObject(UDataflowAgentToolset::GetNodeInfo(First))->GetObjectField(TEXT("properties"))->GetStringField(TEXT("B")).Contains(TEXT("2.5")));

	UDataflowEdNode* Noise = UDataflowAgentToolset::AddNode(Graph, TEXT("FDataflowPerlinNoiseGeneratorNode"), TEXT("Noise"), TEXT("{\"Offset\": 0.0000001}"), 0, 300);
	const TSharedPtr<FDataflowNode> NoiseNode = Noise ? Noise->GetDataflowNode() : nullptr;
	const FFloatProperty* OffsetProperty = NoiseNode ? CastField<FFloatProperty>(NoiseNode->TypedScriptStruct()->FindPropertyByName(TEXT("Offset"))) : nullptr;
	if (TestNotNull(TEXT("AddNode adds a node with a float property"), OffsetProperty) && OffsetProperty)
	{
		const float Offset = OffsetProperty->GetPropertyValue_InContainer(NoiseNode.Get());
		TestTrue(TEXT("AddNode keeps the digits of a small number"), FMath::IsNearlyEqual(Offset, 1e-7f, 1e-12f));
	}
	UDataflowAgentToolset::RemoveNode(Graph, Noise);

	UDataflowAgentToolset::RepositionNode(Second, 500, 100);
	TestEqual(TEXT("RepositionNode moves the node"), Second->NodePosX, 500);

	UDataflowAgentToolset::DisconnectNodePins(First, TEXT("Result"), Second, TEXT("A"));
	TestEqual(TEXT("DisconnectNodePins removes the connection"), ParseObject(UDataflowAgentToolset::GetGraphStructure(Graph))->GetArrayField(TEXT("connections")).Num(), 0);

	const FString Variable = UDataflowAgentToolset::AddVariable(Graph, TEXT("Scale"), TEXT("Float"));
	TestEqual(TEXT("AddVariable takes the legacy type names"), Variable, FString(TEXT("Scale")));
	UDataflowAgentToolset::SetVariable(Graph, TEXT("Scale"), TEXT("3.0"));
	const TArray<TSharedPtr<FJsonValue>> Variables = ParseArray(UDataflowAgentToolset::ListVariables(Graph));
	if (TestEqual(TEXT("ListVariables lists the variable"), Variables.Num(), 1))
	{
		TestEqual(TEXT("Variable type"), Variables[0]->AsObject()->GetStringField(TEXT("type")), FString(TEXT("float")));
		TestTrue(TEXT("SetVariable sets the value"), Variables[0]->AsObject()->GetStringField(TEXT("value")).StartsWith(TEXT("3.0")));
	}
	UDataflowAgentToolset::RemoveVariable(Graph, TEXT("Scale"));
	TestEqual(TEXT("RemoveVariable"), ParseArray(UDataflowAgentToolset::ListVariables(Graph)).Num(), 0);

	const FString CommentId = UDataflowAgentToolset::AddCommentBox(Graph, { First, Second }, TEXT("Sum"), FLinearColor::White);
	TestFalse(TEXT("AddCommentBox returns the comment id"), CommentId.IsEmpty());
	UDataflowAgentToolset::RemoveCommentBox(Graph, CommentId);

	UDataflowAgentToolset::RemoveNode(Graph, First);
	TestEqual(TEXT("RemoveNode"), ParseObject(UDataflowAgentToolset::GetGraphStructure(Graph))->GetArrayField(TEXT("nodes")).Num(), 1);

	TestTrue(TEXT("ListDataflowCompatibleAssetTypes lists geometry collections"), UDataflowAgentToolset::ListDataflowCompatibleAssetTypes().Contains(TEXT("\"GeometryCollection\"")));
	TestTrue(TEXT("ListDataflowTemplatesForAssetClass starts with the blank template"), UDataflowAgentToolset::ListDataflowTemplatesForAssetClass(TEXT("GeometryCollection"), true).StartsWith(TEXT("[{\"templateId\":\"\"")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
