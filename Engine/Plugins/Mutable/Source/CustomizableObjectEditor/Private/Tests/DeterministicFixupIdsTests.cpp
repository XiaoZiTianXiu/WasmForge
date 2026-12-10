// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectGraph.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EdGraph/EdGraphPin.h"
#include "Misc/AutomationTest.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeReroute.h"
#include "UObject/Package.h"

/**
 * Runs the same scripted fixup on two graphs with the same path and compares the pin ids, node guids and node names they get.
 * The graphs live in the transient package and hold a handful of nodes, so the test needs no assets.
 */
namespace UE::Mutable::Private::DeterministicFixupIdsTests
{
namespace
{
	const TCHAR* GraphName = TEXT("MutableDeterministicFixupIdsTestGraph");
	const FGuid SourceNodeGuid(0x5A3C1E27U, 0x0D8B4F6AU, 0x9E21C4B7U, 0x13F06D58U);
	constexpr int32 FixupVersion = 1;

	struct FFixupResult
	{
		TArray<FGuid> SourcePinIds;
		TArray<FGuid> CreatedNodeGuids;
		TArray<FName> CreatedNodeNames;
		TArray<FGuid> CreatedNodePinIds;
	};

	UCustomizableObjectGraph* CreateGraph(const TCHAR* Name)
	{
		UCustomizableObjectGraph* Graph = NewObject<UCustomizableObjectGraph>(GetTransientPackage(), Name, RF_Transient);

		UCustomizableObjectNodeReroute* SourceNode = NewObject<UCustomizableObjectNodeReroute>(Graph, TEXT("SourceNode"), RF_Transient);
		SourceNode->NodeGuid = SourceNodeGuid;
		Graph->AddNode(SourceNode, false, false);

		return Graph;
	}

	/** Free the graph name, so the next graph gets the same path. */
	void DestroyGraph(UCustomizableObjectGraph* Graph)
	{
		Graph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
		Graph->MarkAsGarbage();
	}

	UCustomizableObjectNodeReroute* GetSourceNode(UCustomizableObjectGraph& Graph)
	{
		return CastChecked<UCustomizableObjectNodeReroute>(Graph.Nodes[0]);
	}

	/** Mirrors a node fixup: adds pins to the source node (one with a repeated name) and creates two nodes from a template. */
	FFixupResult RunFixup(UCustomizableObjectGraph& Graph)
	{
		FFixupResult Result;

		UCustomizableObjectNodeReroute* SourceNode = GetSourceNode(Graph);
		const FName Category = UEdGraphSchema_CustomizableObject::PC_Wildcard;

		FDeterministicFixupIdScope IdScope;
		FDeterministicFixupSourceScope SourceScope(*SourceNode, FixupVersion);

		Result.SourcePinIds.Add(SourceNode->CustomCreatePin(EGPD_Input, Category, TEXT("InputPin"), FText::GetEmpty())->PinId);
		Result.SourcePinIds.Add(SourceNode->CustomCreatePin(EGPD_Output, Category, TEXT("OutputPin"), FText::GetEmpty())->PinId);
		Result.SourcePinIds.Add(SourceNode->CustomCreatePin(EGPD_Input, Category, TEXT("InputPin"), FText::GetEmpty())->PinId);

		// Transient package templates have a number that depends on the process history, which the created node must not inherit.
		const UCustomizableObjectNodeReroute* NodeTemplate = NewObject<UCustomizableObjectNodeReroute>(GetTransientPackage(), NAME_None, RF_Transient);

		for (int32 Index = 0; Index < 2; ++Index)
		{
			UCustomizableObjectNodeReroute* NewNode = DuplicateObject<UCustomizableObjectNodeReroute>(NodeTemplate, &Graph, MakeNewNodeName(Graph, *NodeTemplate));
			Graph.AddNode(NewNode, false, false);
			CreateNewNodeGuid(*NewNode);
			CastChecked<UCustomizableObjectNode>(NewNode)->AllocateDefaultPins();

			Result.CreatedNodeGuids.Add(NewNode->NodeGuid);
			Result.CreatedNodeNames.Add(NewNode->GetFName());
			for (const UEdGraphPin* Pin : NewNode->Pins)
			{
				Result.CreatedNodePinIds.Add(Pin->PinId);
			}
		}

		return Result;
	}

	bool AllUnique(const TArray<FGuid>& Ids)
	{
		return TSet<FGuid>(Ids).Num() == Ids.Num();
	}
}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutableDeterministicFixupIdsTest,
	"System.Plugins.Mutable.Determinism.FixupIdsRepeatAcrossLoads", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMutableDeterministicFixupIdsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Mutable::Private;
	using namespace UE::Mutable::Private::DeterministicFixupIdsTests;

	UCustomizableObjectGraph* FirstGraph = CreateGraph(GraphName);
	const FFixupResult First = RunFixup(*FirstGraph);
	DestroyGraph(FirstGraph);

	UCustomizableObjectGraph* SecondGraph = CreateGraph(GraphName);
	const FFixupResult Second = RunFixup(*SecondGraph);

	TestTrue(TEXT("Source node pin ids repeat"), First.SourcePinIds == Second.SourcePinIds);
	TestTrue(TEXT("Created node guids repeat"), First.CreatedNodeGuids == Second.CreatedNodeGuids);
	TestTrue(TEXT("Created node names repeat"), First.CreatedNodeNames == Second.CreatedNodeNames);
	TestTrue(TEXT("Created node pin ids repeat"), First.CreatedNodePinIds == Second.CreatedNodePinIds);

	TestTrue(TEXT("Source node pin ids are unique"), AllUnique(First.SourcePinIds));
	TestTrue(TEXT("Created node guids are unique"), AllUnique(First.CreatedNodeGuids) && !First.CreatedNodeGuids.Contains(SourceNodeGuid));

	// Outside a fixup, pins and nodes keep random ids.
	{
		UCustomizableObjectNodeReroute* SourceNode = GetSourceNode(*SecondGraph);
		const UEdGraphPin* Pin = SourceNode->CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Wildcard, TEXT("OutputPin"), FText::GetEmpty());
		TestTrue(TEXT("Pin ids outside fixups are random"), Pin->PinId.IsValid() && !First.SourcePinIds.Contains(Pin->PinId));

		UCustomizableObjectNodeReroute* Node = NewObject<UCustomizableObjectNodeReroute>(SecondGraph, NAME_None, RF_Transient);
		CreateNewNodeGuid(*Node);
		TestTrue(TEXT("Node guids outside fixups are random"), Node->NodeGuid.IsValid() && !First.CreatedNodeGuids.Contains(Node->NodeGuid));
		TestTrue(TEXT("Node names outside fixups are left to DuplicateObject"), MakeNewNodeName(*SecondGraph, *Node).IsNone());
	}
	DestroyGraph(SecondGraph);

	// A graph with another path, such as a duplicated asset sharing the source node guid, gets other node guids.
	UCustomizableObjectGraph* OtherGraph = CreateGraph(TEXT("MutableDeterministicFixupIdsTestGraphCopy"));
	const FFixupResult Other = RunFixup(*OtherGraph);
	DestroyGraph(OtherGraph);

	TestTrue(TEXT("Created node guids depend on the graph path"), !Other.CreatedNodeGuids.ContainsByPredicate([&First](const FGuid& Guid) { return First.CreatedNodeGuids.Contains(Guid); }));

	// A node that already uses the guid the fixup would give pushes the created node to another one.
	UCustomizableObjectGraph* CollisionGraph = CreateGraph(GraphName);
	UCustomizableObjectNodeReroute* SquatterNode = NewObject<UCustomizableObjectNodeReroute>(CollisionGraph, TEXT("SquatterNode"), RF_Transient);
	SquatterNode->NodeGuid = First.CreatedNodeGuids[0];
	CollisionGraph->AddNode(SquatterNode, false, false);
	const FFixupResult Collision = RunFixup(*CollisionGraph);
	DestroyGraph(CollisionGraph);

	TestTrue(TEXT("Created node guid skips a guid in use"), Collision.CreatedNodeGuids[0] != First.CreatedNodeGuids[0]);
	TestTrue(TEXT("Created node guids stay unique with a guid in use"), AllUnique(Collision.CreatedNodeGuids) && !Collision.CreatedNodeGuids.Contains(First.CreatedNodeGuids[0]));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
