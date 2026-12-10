// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "PCGCommon.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "Tests/PCGTestsCommon.h"
#include "Tests/GraphAuthoring/PCGGraphAuthoringTestHelperSettings.h"

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Misc/ScopedCVar.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace PCGGraphAuthoringTests
{
	UPCGNode* AddNode(UPCGGraph* Graph, EPCGDataType Type)
	{
		UPCGGraphAuthoringTestHelperSettings* Settings = nullptr;
		UPCGNode* Node = Graph->AddNodeOfType<UPCGGraphAuthoringTestHelperSettings>(Settings);
		if (!Node || !Settings)
		{
			return nullptr;
		}

		Settings->PinType = Type;
		Node->UpdateAfterSettingsChangeDuringCreation();
		return Node;
	}
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGGraphEdgeTypesTest, FPCGTestBaseClass, "Plugins.PCG.Graph.Authoring.EdgeTypes", PCGTestsCommon::TestFlags)

bool FPCGGraphEdgeTypesTest::RunTest(const FString& Parameters)
{
	struct FTypeCase
	{
		EPCGDataType From;
		EPCGDataType To;
		EPCGGraphConnectionResult Expected;
	};

	const FTypeCase Cases[] = {
		{EPCGDataType::Point, EPCGDataType::Point, EPCGGraphConnectionResult::Success},
		{EPCGDataType::Point, EPCGDataType::Surface, EPCGGraphConnectionResult::IncompatibleTypes},
		{EPCGDataType::Spline, EPCGDataType::Point, EPCGGraphConnectionResult::RequiresConversion},
		{EPCGDataType::Any, EPCGDataType::Point, EPCGGraphConnectionResult::RequiresFilter}
	};
	
	// Expected errors
	AddExpectedError(TEXT("Pins have incompatible types."), EAutomationExpectedErrorFlags::MatchType::Contains, 2, /*bIsRegex=*/false);
	AddExpectedError(TEXT("Insert a conversion node before connecting these pins."), EAutomationExpectedErrorFlags::MatchType::Contains, 2, /*bIsRegex=*/false);
	AddExpectedError(TEXT("Insert a type filter before connecting these pins."), EAutomationExpectedErrorFlags::MatchType::Contains, 2, /*bIsRegex=*/false);

	for (const FTypeCase& TypeCase : Cases)
	{
		TStrongObjectPtr<UPCGGraph> Graph(NewObject<UPCGGraph>());
		UPCGNode* From = PCGGraphAuthoringTests::AddNode(Graph.Get(), TypeCase.From);
		UPCGNode* To = PCGGraphAuthoringTests::AddNode(Graph.Get(), TypeCase.To);
		TestNotNull(TEXT("Source node"), From);
		TestNotNull(TEXT("Destination node"), To);
		if (From == nullptr || To == nullptr)
		{
			return false;
		}

		FText Reason;
		TestEqual(TEXT("Validation result"), Graph->ValidateEdge(From, "Out", To, "In", Reason), TypeCase.Expected);
		TestTrue(TEXT("Validation does not create edges"), Graph->GetAllEdges().IsEmpty());
		TestEqual(TEXT("Checked addition result"), Graph->TryAddEdge(From, "Out", To, "In", Reason), TypeCase.Expected);
		const bool bSuccess = TypeCase.Expected == EPCGGraphConnectionResult::Success;
		TestEqual(TEXT("Only failures have a reason"), Reason.IsEmpty(), bSuccess);
		TestEqual(TEXT("Only compatible types create an edge"), Graph->GetAllEdges().Num(), bSuccess ? 1 : 0);
		TestEqual(TEXT("AddEdge reports success or failure"), Graph->AddEdge(From, "Out", To, "In"), bSuccess ? To : nullptr);
		Graph->AddLabeledEdge(From, "Out", To, "In");
		TestEqual(TEXT("Legacy calls cannot bypass validation or duplicate edges"), Graph->GetAllEdges().Num(), bSuccess ? 1 : 0);
	}

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGGraphInvalidEdgeTest, FPCGTestBaseClass, "Plugins.PCG.Graph.Authoring.InvalidEdges", PCGTestsCommon::TestFlags)

bool FPCGGraphInvalidEdgeTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UPCGGraph> Graph(NewObject<UPCGGraph>());
	TStrongObjectPtr<UPCGGraph> OtherGraph(NewObject<UPCGGraph>());
	UPCGNode* From = PCGGraphAuthoringTests::AddNode(Graph.Get(), EPCGDataType::Point);
	UPCGNode* To = PCGGraphAuthoringTests::AddNode(Graph.Get(), EPCGDataType::Point);
	UPCGNode* Foreign = PCGGraphAuthoringTests::AddNode(OtherGraph.Get(), EPCGDataType::Point);
	TestNotNull(TEXT("Source node"), From);
	TestNotNull(TEXT("Destination node"), To);
	TestNotNull(TEXT("Foreign node"), Foreign);
	if (From == nullptr || To == nullptr || Foreign == nullptr)
	{
		return false;
	}
	
	// Expected errors
	AddExpectedError(TEXT("has no output pin named 'Missing'"), EAutomationExpectedErrorFlags::MatchType::Contains, 1, /*bIsRegex=*/false);

	FText Reason;
	TestEqual(TEXT("Initial edge"), Graph->TryAddEdge(From, "Out", To, "In", Reason), EPCGGraphConnectionResult::Success);
	const TArray<UPCGEdge*> OriginalEdges = Graph->GetAllEdges();
	TestEqual(TEXT("Null source"), Graph->TryAddEdge(nullptr, "Out", To, "In", Reason), EPCGGraphConnectionResult::InvalidNode);
	TestFalse(TEXT("Null source reason"), Reason.IsEmpty());
	TestEqual(TEXT("Foreign destination"), Graph->TryAddEdge(From, "Out", Foreign, "In", Reason), EPCGGraphConnectionResult::InvalidNode);
	TestFalse(TEXT("Foreign destination reason"), Reason.IsEmpty());
	TestEqual(TEXT("Self connection"), Graph->TryAddEdge(From, "Out", From, "In", Reason), EPCGGraphConnectionResult::InvalidNode);
	TestEqual(TEXT("Missing output"), Graph->TryAddEdge(From, "Missing", To, "In", Reason), EPCGGraphConnectionResult::InvalidPin);
	TestTrue(TEXT("Missing label is named"), Reason.ToString().Contains(TEXT("Missing")));
	TestEqual(TEXT("Missing input"), Graph->TryAddEdge(From, "Out", To, "Missing", Reason), EPCGGraphConnectionResult::InvalidPin);
	TestNull(TEXT("AddEdge no longer reports success for missing labels"), Graph->AddEdge(From, "Missing", To, "In"));
	TestTrue(TEXT("Rejected connections preserve original edges"), Graph->GetAllEdges() == OriginalEdges);
	TestTrue(TEXT("Foreign graph is unchanged"), OtherGraph->GetAllEdges().IsEmpty());
	TestEqual(TEXT("Existing connection succeeds"), Graph->TryAddEdge(From, "Out", To, "In", Reason), EPCGGraphConnectionResult::Success);
	TestTrue(TEXT("Success clears a previous failure reason"), Reason.IsEmpty());
	TestTrue(TEXT("Existing connection preserves edge identity"), Graph->GetAllEdges() == OriginalEdges);
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGGraphCycleTest, FPCGTestBaseClass, "Plugins.PCG.Graph.Authoring.Cycles", PCGTestsCommon::TestFlags)

bool FPCGGraphCycleTest::RunTest(const FString& Parameters)
{
	FScopedCVar<bool> CheckCycles(TEXT("pcg.CheckConnectionCycles"), true);
	TStrongObjectPtr<UPCGGraph> Graph(NewObject<UPCGGraph>());
	TArray<UPCGNode*> Nodes;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UPCGNode* Node = PCGGraphAuthoringTests::AddNode(Graph.Get(), EPCGDataType::Point);
		TestNotNull(TEXT("Test node"), Node);
		if (Node == nullptr)
		{
			return false;
		}

		Nodes.Add(Node);
	}
	
	AddExpectedError(TEXT("Connection would create a cycle"), EAutomationExpectedErrorFlags::MatchType::Contains, 2, /*bIsRegex=*/false);

	FText Reason;
	TestEqual(TEXT("A to B"), Graph->TryAddEdge(Nodes[0], "Out", Nodes[1], "In", Reason), EPCGGraphConnectionResult::Success);
	const TArray<UPCGEdge*> FirstEdge = Graph->GetAllEdges();
	TestEqual(TEXT("Direct back-edge"), Graph->TryAddEdge(Nodes[1], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::CycleDetected);
	TestTrue(TEXT("Cycle reason"), Reason.ToString().Contains(TEXT("cycle")));
	TestTrue(TEXT("Direct rejection preserves edges"), Graph->GetAllEdges() == FirstEdge);
	TestEqual(TEXT("A to C branch"), Graph->TryAddEdge(Nodes[0], "Out", Nodes[2], "In", Reason), EPCGGraphConnectionResult::Success);
	TestEqual(TEXT("B to D"), Graph->TryAddEdge(Nodes[1], "Out", Nodes[3], "In", Reason), EPCGGraphConnectionResult::Success);
	TestEqual(TEXT("C to D join"), Graph->TryAddEdge(Nodes[2], "Out", Nodes[3], "In", Reason), EPCGGraphConnectionResult::Success);
	TestEqual(TEXT("Shared ancestor is not a cycle"), Graph->TryAddEdge(Nodes[1], "Out", Nodes[2], "In", Reason), EPCGGraphConnectionResult::Success);

	UPCGPin* InputPin = Nodes[0]->GetInputPin("In");
	TestNotNull(TEXT("Single input"), InputPin);
	if (InputPin == nullptr)
	{
		return false;
	}

	InputPin->Properties.SetAllowMultipleConnections(false);
	TestEqual(TEXT("E to A existing single input"), Graph->TryAddEdge(Nodes[4], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::Success);
	const TArray<UPCGEdge*> OriginalEdges = Graph->GetAllEdges();
	TestEqual(TEXT("Long back-edge validation"), Graph->ValidateEdge(Nodes[3], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::CycleDetected);
	TestEqual(TEXT("Long back-edge addition"), Graph->TryAddEdge(Nodes[3], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::CycleDetected);
	TestNull(TEXT("AddEdge rejects cycle"), Graph->AddEdge(Nodes[3], "Out", Nodes[0], "In"));
	TestFalse(TEXT("AddLabeledEdge rejects cycle"), Graph->AddLabeledEdge(Nodes[3], "Out", Nodes[0], "In"));
	TestTrue(TEXT("Cycle rejection preserves existing single input and all other edges"), Graph->GetAllEdges() == OriginalEdges);
	TestEqual(TEXT("Duplicate remains valid"), Graph->TryAddEdge(Nodes[0], "Out", Nodes[1], "In", Reason), EPCGGraphConnectionResult::Success);
	TestTrue(TEXT("Duplicate preserves edges"), Graph->GetAllEdges() == OriginalEdges);

	{
		FScopedCVar<bool> DisableCheckCycles(TEXT("pcg.CheckConnectionCycles"), false);
		TestEqual(TEXT("Existing cycle-check override is honored"), Graph->ValidateEdge(Nodes[3], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::Success);
	}

	TestEqual(TEXT("Cycle checking restored"), Graph->ValidateEdge(Nodes[3], "Out", Nodes[0], "In", Reason), EPCGGraphConnectionResult::CycleDetected);
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGGraphConversionCycleTest, FPCGTestBaseClass, "Plugins.PCG.Graph.Authoring.ConversionCycles", PCGTestsCommon::TestFlags)

bool FPCGGraphConversionCycleTest::RunTest(const FString& Parameters)
{
	FScopedCVar<bool> CheckCycles(TEXT("pcg.CheckConnectionCycles"), true);
	for (const EPCGDataType OutputType : {EPCGDataType::Any, EPCGDataType::Spline})
	{
		TStrongObjectPtr<UPCGGraph> Graph(NewObject<UPCGGraph>());
		UPCGNode* From = PCGGraphAuthoringTests::AddNode(Graph.Get(), OutputType);
		UPCGNode* To = PCGGraphAuthoringTests::AddNode(Graph.Get(), EPCGDataType::Point);
		TestNotNull(TEXT("Conversion source"), From);
		TestNotNull(TEXT("Conversion destination"), To);
		if (From == nullptr || To == nullptr)
		{
			return false;
		}

		UPCGPin* InputPin = From->GetInputPin("In");
		TestNotNull(TEXT("Conversion source input"), InputPin);
		if (InputPin == nullptr)
		{
			return false;
		}

		InputPin->Properties.AllowedTypes = EPCGDataType::Any;
		FText Reason;
		const EPCGGraphConnectionResult Expected = OutputType == EPCGDataType::Any
			? EPCGGraphConnectionResult::RequiresFilter : EPCGGraphConnectionResult::RequiresConversion;
		TestEqual(TEXT("Acyclic connection needs an intermediate node"), Graph->ValidateEdge(From, "Out", To, "In", Reason), Expected);
		TestEqual(TEXT("Connect reverse direction"), Graph->TryAddEdge(To, "Out", From, "In", Reason), EPCGGraphConnectionResult::Success);
		const TArray<UPCGEdge*> OriginalEdges = Graph->GetAllEdges();
		TestEqual(TEXT("Cycle takes precedence over conversion"), Graph->TryAddEdge(From, "Out", To, "In", Reason), EPCGGraphConnectionResult::CycleDetected);
		TestTrue(TEXT("Conversion cycle preserves edges"), Graph->GetAllEdges() == OriginalEdges);
		TestEqual(TEXT("Conversion cycle creates no nodes"), Graph->GetNodes().Num(), 2);
	}

	return true;
}

#endif // WITH_EDITOR
