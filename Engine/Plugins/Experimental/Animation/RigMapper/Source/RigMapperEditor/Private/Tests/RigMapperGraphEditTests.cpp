// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EdGraphNode_Comment.h"
#include "Misc/ScopeExit.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphSchema.h"
#include "RigMapperGraphService.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <limits>

namespace UE::RigMapper::EditorGraph::Tests::GraphEdit
{
	static URigMapperDefinition* MakeEmptyDefinition()
	{
		return NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transactional);
	}

	static FRigMapperScriptNodeSpec Spec(ERigMapperFeatureType InType, const FString& InName)
	{
		FRigMapperScriptNodeSpec Result;
		Result.NodeType = InType;
		Result.Name = InName;
		return Result;
	}

	static bool HasNode(const FRigMapperScriptNodeList& InList, const TCHAR* InName)
	{
		return InList.Nodes.ContainsByPredicate([InName](const FRigMapperScriptNodeInfo& Node)
		{
			return Node.Name.Equals(InName, ESearchCase::CaseSensitive);
		});
	}

	static FRigMapperScriptLinkSpec Link(const FString& InFrom, const FString& InTo, int32 InIndex = INDEX_NONE, bool bReplace = false)
	{
		FRigMapperScriptLinkSpec Result;
		Result.FromName = InFrom;
		Result.ToName = InTo;
		Result.InputIndex = InIndex;
		Result.bReplaceExisting = bReplace;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditChainTest,
	"RigMapper.GraphEdit.Chain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditChainTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	if (!TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded)
		|| !TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded)
		|| !TestTrue(TEXT("Add SDK"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::SDK, TEXT("Remap"))).bSucceeded)
		|| !TestTrue(TEXT("Add output"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Output, TEXT("Y"))).bSucceeded))
	{
		return false;
	}
	// Save applies the graph only while it reports unapplied edits; AddNode alone must set that.
	if (const URigMapperDefinitionEditorGraph* AddedGraph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		TestTrue(TEXT("AddNode marks the graph as holding unapplied edits"), AddedGraph->IsDefinitionOutOfSync());
	}

	TestTrue(TEXT("Connect A to Blend"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Blend"), 0)).bSucceeded);
	TestTrue(TEXT("Connect Blend to Remap"), URigMapperGraphService::Connect(Definition, Link(TEXT("Blend"), TEXT("Remap"), 0)).bSucceeded);
	TestTrue(TEXT("Connect Remap to Y"), URigMapperGraphService::Connect(Definition, Link(TEXT("Remap"), TEXT("Y"), 0)).bSucceeded);

	FRigMapperScriptWeightedInput Weighted;
	Weighted.Name = TEXT("A");
	Weighted.Weight = 0.5;
	FRigMapperFeatureRange Range;
	Range.bHasLowerBound = true;
	Range.LowerBound = 0.0;
	Range.bHasUpperBound = true;
	Range.UpperBound = 1.0;
	TestTrue(TEXT("Set WeightedSum"),
		URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { Weighted }, true, Range).bSucceeded);

	TArray<FRigMapperSdkKey> Keys;
	Keys.Add({ 0.0, 0.0 });
	Keys.Add({ 1.0, 0.8 });
	TestTrue(TEXT("Set SDK keys"), URigMapperGraphService::SetSdkKeys(Definition, TEXT("Remap"), Keys).bSucceeded);

	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), Graph))
	{
		return false;
	}
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	TestTrue(TEXT("Scratch has input A"), Scratch->Inputs.Contains(TEXT("A")));
	if (!TestTrue(TEXT("Scratch has output Y"), Scratch->Outputs.Contains(TEXT("Y"))))
	{
		return false;
	}
	TestEqual(TEXT("Y is driven by Remap"), Scratch->Outputs.FindChecked(TEXT("Y")), FString(TEXT("Remap")));
	if (!TestEqual(TEXT("One SDK"), Scratch->Features.SDKs.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("SDK is driven by Blend"), Scratch->Features.SDKs[0].Input, FString(TEXT("Blend")));

	const FRigMapperScriptGraphEditResult Occupied = URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Remap"), 0));
	TestFalse(TEXT("Occupied SDK pin rejects without replace"), Occupied.bSucceeded);
	TestTrue(TEXT("Occupied reject names the occupant"), Occupied.Status.Contains(TEXT("Blend")));

	TestTrue(TEXT("Replace occupied pin"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Remap"), 0, true)).bSucceeded);
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Replaced SDK driver is A"), Scratch->Features.SDKs[0].Input, FString(TEXT("A")));

	const FRigMapperScriptNodeList Nodes = URigMapperDefinitionService::ListNodes(Definition, FString());
	TestTrue(TEXT("ListNodes sees the unsaved graph"), Nodes.bFromEditorGraph);
	TestEqual(TEXT("Four authoring nodes"), Nodes.Nodes.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditSafetyTest,
	"RigMapper.GraphEdit.Safety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditSafetyTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	if (!TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded)
		|| !TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded)
		|| !TestTrue(TEXT("Add SDK"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::SDK, TEXT("Remap"))).bSucceeded)
		|| !TestTrue(TEXT("Connect A to Blend"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Blend"), 0)).bSucceeded)
		|| !TestTrue(TEXT("Connect Blend to Remap"), URigMapperGraphService::Connect(Definition, Link(TEXT("Blend"), TEXT("Remap"), 0)).bSucceeded))
	{
		return false;
	}

	URigMapperDefinitionEditorGraph* GraphBefore = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), GraphBefore))
	{
		return false;
	}
	URigMapperDefinitionEditorGraphNode* BlendNode = GraphBefore->FindFeatureNodeByName(TEXT("Blend"));
	if (!TestNotNull(TEXT("Blend node exists"), BlendNode))
	{
		return false;
	}
	const int32 BlendPinCount = BlendNode->GetInputPins().Num();
	const FRigMapperScriptGraphEditResult Cycle = URigMapperGraphService::Connect(Definition, Link(TEXT("Remap"), TEXT("Blend"), INDEX_NONE));
	TestFalse(TEXT("A cycle is rejected"), Cycle.bSucceeded);
	TestTrue(TEXT("Cycle error names the problem"), Cycle.Status.Contains(TEXT("cycle")));
	TestEqual(TEXT("A rejected append leaves pins unchanged"), BlendNode->GetInputPins().Num(), BlendPinCount);

	const FRigMapperScriptGraphEditResult BadDestination = URigMapperGraphService::Connect(Definition, Link(TEXT("Blend"), TEXT("A"), INDEX_NONE));
	TestFalse(TEXT("An input destination is rejected"), BadDestination.bSucceeded);
	TestEqual(TEXT("A rejected destination leaves pins unchanged"), BlendNode->GetInputPins().Num(), BlendPinCount);

	const FRigMapperScriptGraphEditResult Duplicate = URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A")));
	TestFalse(TEXT("Duplicate names are rejected"), Duplicate.bSucceeded);

	TestTrue(TEXT("Rename"), URigMapperGraphService::RenameNode(Definition, TEXT("A"), TEXT("Source")).bSucceeded);
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	TestNotNull(TEXT("Renamed node is findable"), Graph->FindFeatureNodeByName(TEXT("Source")));
	TestNull(TEXT("Old name is gone"), Graph->FindFeatureNodeByName(TEXT("A")));
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	TestTrue(TEXT("WeightedSum references the new name"), Scratch->Features.WeightedSums[0].Inputs.Contains(TEXT("Source")));

	FRigMapperScriptWeightedInput BadWeighted;
	BadWeighted.Name = TEXT("Missing");
	BadWeighted.Weight = 1.0;
	const int32 BlendPinsBeforeBad = Graph->FindFeatureNodeByName(TEXT("Blend"))->GetInputPins().Num();
	const uint32 NodesBeforeBadWeightedSum = Graph->Nodes.Num();
	UTransBuffer* UndoBuffer = GEditor ? PrivateUndo : nullptr;
	const int32 UndoQueueBeforeWeightedSum = UndoBuffer ? UndoBuffer->GetQueueLength() : 0;
	const FRigMapperScriptGraphEditResult BadWeightedSum = URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { BadWeighted }, false, FRigMapperFeatureRange());
	TestFalse(TEXT("A missing WeightedSum driver is rejected"), BadWeightedSum.bSucceeded);
	TestEqual(TEXT("Rejected WeightedSum did not change pins"), Graph->FindFeatureNodeByName(TEXT("Blend"))->GetInputPins().Num(), BlendPinsBeforeBad);
	TestEqual(TEXT("Rejected WeightedSum did not change graph nodes"), Graph->Nodes.Num(), static_cast<int32>(NodesBeforeBadWeightedSum));
	if (UndoBuffer)
	{
		TestEqual(TEXT("Rejected WeightedSum created no undo entry"), UndoBuffer->GetQueueLength(), UndoQueueBeforeWeightedSum);
	}
	URigMapperDefinition* AfterReject = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(AfterReject);
	if (!TestEqual(TEXT("One WeightedSum"), AfterReject->Features.WeightedSums.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("Rejected WeightedSum did not drop the existing link"), AfterReject->Features.WeightedSums[0].Inputs.Contains(TEXT("Source")));

	if (!TestTrue(TEXT("Add MathOp"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::MathOp, TEXT("Math"))).bSucceeded))
	{
		return false;
	}
	URigMapperDefinitionEditorGraphNode_MathOp* MathNode = Cast<URigMapperDefinitionEditorGraphNode_MathOp>(Graph->FindFeatureNodeByName(TEXT("Math")));
	if (!TestNotNull(TEXT("Math node exists"), MathNode))
	{
		return false;
	}
	const int32 MathPinsBeforeBad = MathNode->GetInputPins().Num();
	const ERigMapperMathOperation MathOperationBeforeBad = MathNode->Operation;
	const int32 MathOperandsBeforeBad = MathNode->Inputs.Num();
	const int32 UndoQueueBeforeMath = UndoBuffer ? UndoBuffer->GetQueueLength() : 0;
	TArray<FRigMapperScriptMathOperand> BadOperands;
	FRigMapperScriptMathOperand BadOperand;
	BadOperand.NodeName = TEXT("Missing");
	BadOperands.Add(BadOperand);
	BadOperand = FRigMapperScriptMathOperand();
	BadOperand.NodeName = TEXT("");
	BadOperand.ConstantValue = 1.0;
	BadOperands.Add(BadOperand);
	const FRigMapperScriptGraphEditResult BadMath = URigMapperGraphService::SetMathOp(Definition, TEXT("Math"), ERigMapperMathOperation::Multiply, BadOperands);
	TestFalse(TEXT("A missing MathOp operand node is rejected"), BadMath.bSucceeded);
	TestNotNull(TEXT("Rejected MathOp did not destroy the node"), Graph->FindFeatureNodeByName(TEXT("Math")));
	TestEqual(TEXT("Rejected MathOp did not change pins"), MathNode->GetInputPins().Num(), MathPinsBeforeBad);
	TestEqual(TEXT("Rejected MathOp did not change the operation"), MathNode->Operation, MathOperationBeforeBad);
	TestEqual(TEXT("Rejected MathOp did not change operands"), MathNode->Inputs.Num(), MathOperandsBeforeBad);
	if (UndoBuffer)
	{
		TestEqual(TEXT("Rejected MathOp created no undo entry"), UndoBuffer->GetQueueLength(), UndoQueueBeforeMath);
	}

	const double NaN = std::numeric_limits<double>::quiet_NaN();
	const int32 NodesBeforeBadArguments = Graph->Nodes.Num();
	FRigMapperScriptNodeSpec BadPosition = Spec(ERigMapperFeatureType::Input, TEXT("Placed"));
	BadPosition.bHasPosition = true;
	BadPosition.PositionX = NaN;
	TestFalse(TEXT("A non-finite AddNode position is rejected"), URigMapperGraphService::AddNode(Definition, BadPosition).bSucceeded);
	BadPosition.PositionX = 0.0;
	BadPosition.PositionY = static_cast<double>(MAX_int32);
	TestFalse(TEXT("MAX_int32 is rejected (it rounds past int32 as float)"), URigMapperGraphService::AddNode(Definition, BadPosition).bSucceeded);
	BadPosition.PositionY = 16777217.0;
	TestFalse(TEXT("Just past the float-exact bound is rejected"), URigMapperGraphService::AddNode(Definition, BadPosition).bSucceeded);
	TestFalse(TEXT("SetNodePosition shares the bound"), URigMapperGraphService::SetNodePosition(Definition, TEXT("Math"), 0.0, 16777217.0).bSucceeded);
	TestEqual(TEXT("Rejected AddNode positions create no node"), Graph->Nodes.Num(), NodesBeforeBadArguments);

	TArray<FRigMapperScriptMathOperand> TooManyOperands;
	TooManyOperands.AddDefaulted(2);
	TestFalse(TEXT("A unary MathOp rejects a second operand"),
		URigMapperGraphService::SetMathOp(Definition, TEXT("Math"), ERigMapperMathOperation::Abs, TooManyOperands).bSucceeded);
	TestEqual(TEXT("Rejected MathOp arity did not change operands"), MathNode->Inputs.Num(), MathOperandsBeforeBad);

	FRigMapperScriptWeightedInput SourceWeight;
	SourceWeight.Name = TEXT("Source");
	SourceWeight.Weight = 1.0;
	FRigMapperFeatureRange NaNRange;
	NaNRange.bHasLowerBound = true;
	NaNRange.LowerBound = NaN;
	NaNRange.bHasUpperBound = true;
	NaNRange.UpperBound = 1.0;
	TestFalse(TEXT("A non-finite WeightedSum range is rejected"),
		URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { SourceWeight }, true, NaNRange).bSucceeded);

	const int32 BeforeRemove = Graph->Nodes.Num();
	TestTrue(TEXT("Remove SDK"), URigMapperGraphService::RemoveNode(Definition, TEXT("Remap")).bSucceeded);
	TestEqual(TEXT("One node was removed"), Graph->Nodes.Num(), BeforeRemove - 1);
	TestNull(TEXT("Removed node is gone from the map"), Graph->FindFeatureNodeByName(TEXT("Remap")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditUndoTest,
	"RigMapper.GraphEdit.Undo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED isolated graph-edit undo: an idle editor is required."));
		return true;
	}
	UTransactor* Previous = GEditor->Trans;
	UTransBuffer* Buffer = NewObject<UTransBuffer>();
	Buffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = Buffer;
	ON_SCOPE_EXIT
	{
		GEditor->Trans = Previous;
	};

	URigMapperDefinition* Definition = MakeEmptyDefinition();
	TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded);
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	const int32 AfterAdd = Graph->Nodes.Num();
	TestEqual(TEXT("The add is exactly one undo entry"), Buffer->GetQueueLength(), 1);
	TestTrue(TEXT("Undo the add"), Buffer->Undo());
	TestNull(TEXT("Undo removes the node lookup"), Graph->FindFeatureNodeByName(TEXT("A")));
	TestTrue(TEXT("Undo removes the node"), Graph->Nodes.Num() < AfterAdd);
	TestTrue(TEXT("Redo the add"), Buffer->Redo());
	TestNotNull(TEXT("Redo restores the node lookup"), Graph->FindFeatureNodeByName(TEXT("A")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditNodeOnlyUndoTest,
	"RigMapper.GraphEdit.NodeOnlyUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditNodeOnlyUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED node-only undo: an idle editor is required."));
		return true;
	}
	UTransactor* Previous = GEditor->Trans;
	UTransBuffer* Buffer = NewObject<UTransBuffer>();
	Buffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = Buffer;
	ON_SCOPE_EXIT
	{
		GEditor->Trans = Previous;
	};

	// Start from a graph built from (and in sync with) its definition, with no editor open.
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	Definition->Inputs.Add(TEXT("A"));
	FRigMapperWsFeature Blend;
	Blend.Name = TEXT("Blend");
	Blend.Inputs.Add(TEXT("A"), 1.0);
	Definition->Features.WeightedSums.Add(Blend);
	Definition->Outputs.Add(TEXT("Y"), TEXT("Blend"));
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	if (!TestNotNull(TEXT("Graph created"), Graph) || !TestFalse(TEXT("A rebuilt graph starts in sync"), Graph->IsDefinitionOutOfSync()))
	{
		return false;
	}

	TestTrue(TEXT("Rename A"), URigMapperGraphService::RenameNode(Definition, TEXT("A"), TEXT("Renamed")).bSucceeded);
	TestTrue(TEXT("Rename marks unapplied edits"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("Undo the rename"), Buffer->Undo());
	URigMapperDefinitionEditorGraphNode* Restored = Graph->FindFeatureNodeByName(TEXT("A"));
	if (TestNotNull(TEXT("Undo restores the old name's lookup"), Restored))
	{
		TestEqual(TEXT("The looked-up node carries the old name"), Restored->NodeName, FString(TEXT("A")));
	}
	TestNull(TEXT("Undo drops the new name's lookup"), Graph->FindFeatureNodeByName(TEXT("Renamed")));
	TestFalse(TEXT("Undoing the rename clears unapplied edits"), Graph->IsDefinitionOutOfSync());

	FRigMapperScriptWeightedInput Half;
	Half.Name = TEXT("A");
	Half.Weight = 0.5;
	TestTrue(TEXT("Set WeightedSum"), URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { Half }, false, FRigMapperFeatureRange()).bSucceeded);
	TestTrue(TEXT("SetWeightedSum marks unapplied edits"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("Undo the WeightedSum edit"), Buffer->Undo());
	TestFalse(TEXT("Undoing the WeightedSum edit clears unapplied edits"), Graph->IsDefinitionOutOfSync());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditRemovedPinsDropLinksTest,
	"RigMapper.GraphEdit.RemovedPinsDropLinks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditRemovedPinsDropLinksTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	// Shrinking a bulk-set node removes trailing pins; their former drivers must not keep stale links.
	// (UEdGraphNode::RemovePin breaks links via UEdGraphPin::MarkAsGarbage -> DestroyImpl(true).)
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	for (const TCHAR* Name : { TEXT("A"), TEXT("B"), TEXT("C") })
	{
		if (!TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, Name)).bSucceeded))
		{
			return false;
		}
	}
	if (!TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded)
		|| !TestTrue(TEXT("Add math op"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::MathOp, TEXT("Total"))).bSucceeded))
	{
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), Graph))
	{
		return false;
	}
	const URigMapperDefinitionEditorGraphNode* B = Graph->FindFeatureNodeByName(TEXT("B"));
	const URigMapperDefinitionEditorGraphNode* C = Graph->FindFeatureNodeByName(TEXT("C"));
	if (!TestNotNull(TEXT("B exists"), B) || !TestNotNull(TEXT("C exists"), C))
	{
		return false;
	}

	FRigMapperScriptWeightedInput WeightA;
	WeightA.Name = TEXT("A");
	WeightA.Weight = 1.0;
	FRigMapperScriptWeightedInput WeightB;
	WeightB.Name = TEXT("B");
	WeightB.Weight = 1.0;
	TestTrue(TEXT("WeightedSum with two inputs"),
		URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { WeightA, WeightB }, false, FRigMapperFeatureRange()).bSucceeded);
	TestEqual(TEXT("B drives the WeightedSum"), B->GetOutputPin()->LinkedTo.Num(), 1);
	TestTrue(TEXT("Shrink the WeightedSum"),
		URigMapperGraphService::SetWeightedSum(Definition, TEXT("Blend"), { WeightA }, false, FRigMapperFeatureRange()).bSucceeded);
	TestEqual(TEXT("A removed WeightedSum pin leaves no link on its former driver"), B->GetOutputPin()->LinkedTo.Num(), 0);

	TArray<FRigMapperScriptMathOperand> Operands;
	for (const TCHAR* Name : { TEXT("A"), TEXT("B"), TEXT("C") })
	{
		Operands.AddDefaulted_GetRef().NodeName = Name;
	}
	TestTrue(TEXT("MathOp with three operands"),
		URigMapperGraphService::SetMathOp(Definition, TEXT("Total"), ERigMapperMathOperation::Sum, Operands).bSucceeded);
	TestEqual(TEXT("C drives the MathOp"), C->GetOutputPin()->LinkedTo.Num(), 1);
	Operands.Pop();
	TestTrue(TEXT("Shrink the MathOp"),
		URigMapperGraphService::SetMathOp(Definition, TEXT("Total"), ERigMapperMathOperation::Sum, Operands).bSucceeded);
	TestEqual(TEXT("A removed MathOp pin leaves no link on its former driver"), C->GetOutputPin()->LinkedTo.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditRepeatedDriversTest,
	"RigMapper.GraphEdit.RepeatedDrivers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditRepeatedDriversTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	if (!TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded)
		|| !TestTrue(TEXT("Add multiply"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Multiply, TEXT("Square"))).bSucceeded)
		|| !TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded)
		|| !TestTrue(TEXT("Add SDK"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::SDK, TEXT("Remap"))).bSucceeded))
	{
		return false;
	}

	// Multiply inputs are an ordered array; A x A is a valid square.
	TestTrue(TEXT("Append A to Square"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Square"))).bSucceeded);
	TestTrue(TEXT("Append A to Square again"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Square"))).bSucceeded);
	// WeightedSum inputs are name-keyed; a repeated append is a no-op.
	TestTrue(TEXT("Append A to Blend"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Blend"))).bSucceeded);
	const FRigMapperScriptGraphEditResult RepeatedWs = URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Blend")));
	TestTrue(TEXT("Repeated WeightedSum append succeeds"), RepeatedWs.bSucceeded);
	TestTrue(TEXT("Repeated WeightedSum append reports the existing link"), RepeatedWs.Status.Contains(TEXT("Already connected")));

	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), Graph))
	{
		return false;
	}
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	if (TestEqual(TEXT("One Multiply"), Scratch->Features.Multiply.Num(), 1))
	{
		TestEqual(TEXT("Square multiplies A by A"), Scratch->Features.Multiply[0].Inputs, TArray<FString>({ TEXT("A"), TEXT("A") }));
	}
	if (TestEqual(TEXT("One WeightedSum"), Scratch->Features.WeightedSums.Num(), 1))
	{
		TestEqual(TEXT("Blend has A once"), Scratch->Features.WeightedSums[0].Inputs.Num(), 1);
	}

	// SDK validation requires strictly increasing In values, not tolerance-separated ones.
	TArray<FRigMapperSdkKey> CloseKeys;
	CloseKeys.Add({ 0.0, 0.0 });
	CloseKeys.Add({ 1.0e-9, 1.0 });
	TestTrue(TEXT("Closely spaced distinct SDK keys are accepted"), URigMapperGraphService::SetSdkKeys(Definition, TEXT("Remap"), CloseKeys).bSucceeded);
	TArray<FRigMapperSdkKey> RepeatedKeys;
	RepeatedKeys.Add({ 0.5, 0.0 });
	RepeatedKeys.Add({ 0.0, 0.0 });
	RepeatedKeys.Add({ 0.5, 1.0 });
	TestFalse(TEXT("An exactly repeated SDK In value is rejected"), URigMapperGraphService::SetSdkKeys(Definition, TEXT("Remap"), RepeatedKeys).bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditRenameKeepsInputIndexTest,
	"RigMapper.GraphEdit.RenameKeepsInputIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditRenameKeepsInputIndexTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	// Y is driven by B, so output-first traversal reaches B before A; the runtime index of each input
	// is its array position and must survive a rename of A.
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	Definition->Inputs = { TEXT("A"), TEXT("B") };
	Definition->Outputs.Add(TEXT("Y"), TEXT("B"));
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is created"), Graph))
	{
		return false;
	}
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("The built graph keeps the definition input order"), Scratch->Inputs, TArray<FString>({ TEXT("A"), TEXT("B") }));

	TestTrue(TEXT("Rename A"), URigMapperGraphService::RenameNode(Definition, TEXT("A"), TEXT("RenamedA")).bSucceeded);
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("The renamed input keeps index 0 and B keeps index 1"), Scratch->Inputs,
		TArray<FString>({ TEXT("RenamedA"), TEXT("B") }));

	TestTrue(TEXT("Add input C"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("C"))).bSucceeded);
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("A new input is appended"), Scratch->Inputs, TArray<FString>({ TEXT("RenamedA"), TEXT("B"), TEXT("C") }));

	// Applying to the asset and rebuilding from it must reproduce the same order.
	Graph->ApplyToDefinition();
	Graph->RebuildGraph();
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("A rebuilt graph keeps the applied order"), Scratch->Inputs, TArray<FString>({ TEXT("RenamedA"), TEXT("B"), TEXT("C") }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditLegacyInputOrderTest,
	"RigMapper.GraphEdit.LegacyInputOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditLegacyInputOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	Definition->Inputs = { TEXT("A"), TEXT("B") };
	Definition->Outputs.Add(TEXT("Y"), TEXT("B"));
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is created"), Graph))
	{
		return false;
	}
	// Simulate a graph saved before inputs were constructed first: B's node ahead of A's.
	const int32 IndexA = Graph->Nodes.IndexOfByKey(Graph->FindFeatureNodeByName(TEXT("A")));
	const int32 IndexB = Graph->Nodes.IndexOfByKey(Graph->FindFeatureNodeByName(TEXT("B")));
	if (!TestTrue(TEXT("Both input nodes exist"), IndexA != INDEX_NONE && IndexB != INDEX_NONE))
	{
		return false;
	}
	Graph->Nodes.Swap(IndexA, IndexB);
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("The simulated legacy graph compiles inputs out of order"), Scratch->Inputs, TArray<FString>({ TEXT("B"), TEXT("A") }));

	TestEqual(TEXT("Re-acquiring the graph keeps the same object"), UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition), Graph);
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Re-acquiring an in-sync graph restores definition input order"), Scratch->Inputs, TArray<FString>({ TEXT("A"), TEXT("B") }));

	TestTrue(TEXT("Rename A"), URigMapperGraphService::RenameNode(Definition, TEXT("A"), TEXT("RenamedA")).bSucceeded);
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Renaming after normalization keeps indices"), Scratch->Inputs, TArray<FString>({ TEXT("RenamedA"), TEXT("B") }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditRejectedEditKeepsPackageCleanTest,
	"RigMapper.GraphEdit.RejectedEditKeepsPackageClean",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditRejectedEditKeepsPackageCleanTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	// The transient package is never dirtied, so a real (unsaved) package is needed to observe the flag.
	const FString PackageName = FString::Printf(TEXT("/Temp/RigMapperGraphEditClean_%s"), *FGuid::NewGuid().ToString());
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(Package, TEXT("Definition"), RF_Public | RF_Standalone | RF_Transactional);
	ON_SCOPE_EXIT
	{
		Definition->ClearFlags(RF_Public | RF_Standalone);
		Definition->MarkAsGarbage();
		Package->MarkAsGarbage();
	};
	Definition->Inputs.Add(TEXT("A"));
	Package->SetDirtyFlag(false);

	const FRigMapperScriptGraphEditResult Rejected = URigMapperGraphService::RemoveNode(Definition, TEXT("Missing"));
	TestFalse(TEXT("Removing a missing node is rejected"), Rejected.bSucceeded);
	TestNotNull(TEXT("The rejected edit still prepared an editor graph"), UE::RigMapper::EditorGraph::FindInitializedGraph(Definition));
	TestFalse(TEXT("A rejected edit does not dirty the package"), Package->IsDirty());

	TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("B"))).bSucceeded);
	TestTrue(TEXT("A committed edit dirties the package"), Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditExternalDefinitionChangeTest,
	"RigMapper.GraphEdit.ExternalDefinitionChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditExternalDefinitionChangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	const FString PackageName = FString::Printf(TEXT("/Temp/RigMapperGraphEditExternal_%s"), *FGuid::NewGuid().ToString());
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(Package, TEXT("Definition"), RF_Public | RF_Standalone | RF_Transactional);
	ON_SCOPE_EXIT
	{
		Definition->ClearFlags(RF_Public | RF_Standalone);
		Definition->MarkAsGarbage();
		Package->MarkAsGarbage();
	};
	Definition->Inputs.Add(TEXT("A"));
	Definition->Outputs.Add(TEXT("Y"), TEXT("A"));
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	if (!TestNotNull(TEXT("Graph created"), Graph))
	{
		return false;
	}
	const FRigMapperScriptGraphEditResult CommentResult = URigMapperGraphService::AddComment(Definition, TEXT("Keep me"), { TEXT("A") });
	TestTrue(TEXT("Add comment"), CommentResult.bSucceeded);
	Package->SetDirtyFlag(false);

	// A bake or JSON import changes the definition while no editor is open to resync the graph.
	Definition->Outputs.Add(TEXT("Z"), TEXT("A"));
	const FRigMapperScriptNodeList Synced = URigMapperDefinitionService::ListNodes(Definition, FString());
	TestTrue(TEXT("Reads come from the editor graph"), Synced.bFromEditorGraph);
	TestTrue(TEXT("An in-sync graph adopts the external output"), HasNode(Synced, TEXT("Z")));
	TestFalse(TEXT("Adopting the change leaves no unapplied edits"), Graph->IsDefinitionOutOfSync());
	// Comment boxes are not stored in the definition, so rebuilding from it must keep them.
	const bool bCommentKept = Graph->Nodes.ContainsByPredicate([&CommentResult](const UEdGraphNode* Node)
	{
		return Node && Node->IsA<UEdGraphNode_Comment>() && Node->NodeGuid == CommentResult.AffectedNodeGuid;
	});
	TestTrue(TEXT("Adopting the change keeps graph comments"), bCommentKept);
	TestFalse(TEXT("Adopting the change does not dirty the package"), Package->IsDirty());

	TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("B"))).bSucceeded);
	Definition->Outputs.Add(TEXT("W"), TEXT("A"));
	const FRigMapperScriptNodeList Kept = URigMapperDefinitionService::ListNodes(Definition, FString());
	TestTrue(TEXT("A graph with unapplied edits keeps them"), HasNode(Kept, TEXT("B")));
	TestFalse(TEXT("A graph with unapplied edits does not adopt the external output"), HasNode(Kept, TEXT("W")));
	TestTrue(TEXT("The conflict stays visible"), URigMapperDefinitionService::GetDocument(Definition).bInSyncConflict);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditLayoutKeepsCommentsTest,
	"RigMapper.GraphEdit.LayoutKeepsComments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditLayoutKeepsCommentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED comment layout: an idle editor is required."));
		return true;
	}
	// Comment edits transact; keep them, and the undo checked below, out of the editor's undo history.
	const TStrongObjectPtr<UTransactor> PreviousTrans(GEditor->Trans);
	const TStrongObjectPtr<UTransBuffer> PrivateUndo(NewObject<UTransBuffer>());
	PrivateUndo->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateUndo.Get();
	ON_SCOPE_EXIT
	{
		GEditor->Trans = PreviousTrans.Get();
		PrivateUndo->Reset(FText::FromString(TEXT("Comment layout test")));
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	Definition->Inputs = { TEXT("A"), TEXT("B") };
	Definition->Outputs.Add(TEXT("Y"), TEXT("A"));
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	if (!TestNotNull(TEXT("Graph created"), Graph))
	{
		return false;
	}
	const FRigMapperScriptGraphEditResult CommentResult = URigMapperGraphService::AddComment(Definition, TEXT("Around A"), { TEXT("A") });
	const TArray<URigMapperDefinitionEditorGraphNode*> InputNodes = Graph->GetNodesByName({ TEXT("A") }, {}, {}, {});
	const TObjectPtr<UEdGraphNode>* CommentNodePtr = Graph->Nodes.FindByPredicate([&CommentResult](const UEdGraphNode* Node)
	{
		return Node && Node->IsA<UEdGraphNode_Comment>() && Node->NodeGuid == CommentResult.AffectedNodeGuid;
	});
	if (!TestTrue(TEXT("Add comment"), CommentResult.bSucceeded) || !TestEqual(TEXT("Input node found"), InputNodes.Num(), 1)
		|| !TestNotNull(TEXT("Comment node found"), CommentNodePtr))
	{
		return false;
	}
	URigMapperDefinitionEditorGraphNode* InputNode = InputNodes[0];
	UEdGraphNode* CommentNode = *CommentNodePtr;

	// Drag the node and its comment away together, so the layout has to move them back.
	constexpr int32 DragOffset = 5000;
	InputNode->NodePosX += DragOffset;
	CommentNode->NodePosX += DragOffset;
	TestTrue(TEXT("Arrange the graph"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);

	TestTrue(TEXT("Layout moved the node"), InputNode->NodePosX < DragOffset);
	auto IsEnclosed = [CommentNode](const URigMapperDefinitionEditorGraphNode* InNode)
	{
		const FVector2D NodeCenter = FVector2D(InNode->NodePosX, InNode->NodePosY) + InNode->GetDimensions() * 0.5;
		return NodeCenter.X >= CommentNode->NodePosX && NodeCenter.X <= CommentNode->NodePosX + CommentNode->NodeWidth
			&& NodeCenter.Y >= CommentNode->NodePosY && NodeCenter.Y <= CommentNode->NodePosY + CommentNode->NodeHeight;
	};
	TestTrue(TEXT("The comment still encloses its node after layout"), IsEnclosed(InputNode));

	// A rebuild from the definition recreates the node at a new position; the kept comment must follow it.
	InputNode->NodePosX += DragOffset;
	CommentNode->NodePosX += DragOffset;
	Definition->Outputs.Add(TEXT("Z"), TEXT("B"));
	Graph->SyncGraphFromDefinition();
	const TArray<URigMapperDefinitionEditorGraphNode*> RebuiltNodes = Graph->GetNodesByName({ TEXT("A") }, {}, {}, {});
	if (!TestEqual(TEXT("Rebuilt input node found"), RebuiltNodes.Num(), 1)
		|| !TestTrue(TEXT("The comment survives the rebuild"), Graph->Nodes.Contains(CommentNode)))
	{
		return false;
	}
	TestTrue(TEXT("The rebuild recreated the node away from the dragged position"), RebuiltNodes[0]->NodePosX < DragOffset);
	TestTrue(TEXT("The comment encloses the recreated node after the rebuild"), IsEnclosed(RebuiltNodes[0]));
	{
		const auto GetRebuiltEnclosedNames = [&Definition, &CommentResult]()
		{
			const FRigMapperScriptCommentList List = URigMapperGraphService::ListComments(Definition);
			const FRigMapperScriptCommentInfo* Info = List.Comments.FindByPredicate([&CommentResult](const FRigMapperScriptCommentInfo& InInfo)
			{
				return InInfo.Guid == CommentResult.AffectedNodeGuid;
			});
			return Info ? Info->EnclosedNodeNames : TArray<FString>();
		};
		// The rebuild places the recreated nodes itself, so without any layout call the comment encloses only
		// what it held before, not nodes stacked at default positions under its box.
		TestEqual(TEXT("Right after the rebuild the comment encloses what it held before"), GetRebuiltEnclosedNames(),
			TArray<FString>({ TEXT("A") }));
		// Membership follows the graph editor, which moves only nodes wholly inside the box at their current size:
		// a node now larger than the box is not enclosed, however it was fitted.
		const FVector2D FittedSize = RebuiltNodes[0]->GetDimensions();
		RebuiltNodes[0]->SetDimensions(FittedSize + FVector2D(400.0, 200.0));
		TestTrue(TEXT("A node larger than the box is not enclosed"), GetRebuiltEnclosedNames().IsEmpty());
		RebuiltNodes[0]->SetDimensions(FittedSize);
		TestEqual(TEXT("Back at its fitted size the node is enclosed again"), GetRebuiltEnclosedNames(),
			TArray<FString>({ TEXT("A") }));
		// A widget can measure the recreated node only after the rebuild fitted the box around it. The next layout
		// refits the box around what the rebuild put in it rather than dropping the node that outgrew it.
		RebuiltNodes[0]->SetDimensions(FittedSize + FVector2D(400.0, 200.0));
		TestTrue(TEXT("Arrange after the node was measured"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
		TestEqual(TEXT("The layout refits the comment around the measured node"), GetRebuiltEnclosedNames(),
			TArray<FString>({ TEXT("A") }));
		RebuiltNodes[0]->SetDimensions(FittedSize);
	}
	TestTrue(TEXT("Arrange the rebuilt graph"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
	TestTrue(TEXT("The comment encloses the recreated node after layout"), IsEnclosed(RebuiltNodes[0]));

	// Moving the comment off its nodes after a rebuild means the nodes it held then no longer describe it.
	InputNode = RebuiltNodes[0];
	InputNode->NodePosX += DragOffset;
	CommentNode->NodePosX += DragOffset;
	Definition->Outputs.Add(TEXT("W"), TEXT("B"));
	Graph->SyncGraphFromDefinition();
	// Resizing the comment in place after a rebuild also means the nodes it held then no longer describe it.
	FRigMapperScriptCommentUpdate Shrink;
	Shrink.bSetBounds = true;
	Shrink.X = CommentNode->NodePosX;
	Shrink.Y = CommentNode->NodePosY;
	Shrink.Width = 10.0;
	Shrink.Height = 10.0;
	TestTrue(TEXT("Shrink the comment in place"), URigMapperGraphService::UpdateComment(Definition, CommentResult.AffectedNodeGuid, Shrink).bSucceeded);
	// Undoing the resize restores the fitted bounds but not what the rebuild put in the box: a node that has since
	// outgrown the box must not make the layout refit it.
	TestTrue(TEXT("Undo the shrink"), PrivateUndo->Undo());
	const TArray<URigMapperDefinitionEditorGraphNode*> ShrinkNodes = Graph->GetNodesByName({ TEXT("A") }, {}, {}, {});
	if (TestEqual(TEXT("A found after the rebuild before the shrink"), ShrinkNodes.Num(), 1))
	{
		const FVector2D ShrinkFittedSize = ShrinkNodes[0]->GetDimensions();
		const int32 RestoredWidth = CommentNode->NodeWidth;
		TestNotEqual(TEXT("Undo restores the fitted width"), RestoredWidth, 10);
		ShrinkNodes[0]->SetDimensions(ShrinkFittedSize + FVector2D(400.0, 200.0));
		TestTrue(TEXT("Arrange after undoing the shrink"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
		TestEqual(TEXT("Layout does not refit the restored comment around a node that outgrew it"), CommentNode->NodeWidth, RestoredWidth);
		ShrinkNodes[0]->SetDimensions(ShrinkFittedSize);
	}
	TestTrue(TEXT("Shrink the comment in place again"),
		URigMapperGraphService::UpdateComment(Definition, CommentResult.AffectedNodeGuid, Shrink).bSucceeded);
	TestTrue(TEXT("Arrange after shrinking the comment"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
	TestEqual(TEXT("Layout leaves the shrunk comment's width"), CommentNode->NodeWidth, 10);
	FRigMapperScriptCommentUpdate EncloseA;
	EncloseA.bSetEnclosedNodes = true;
	EncloseA.EncloseNames = { TEXT("A") };
	TestTrue(TEXT("Fit the comment around A again"), URigMapperGraphService::UpdateComment(Definition, CommentResult.AffectedNodeGuid, EncloseA).bSucceeded);
	Definition->Outputs.Add(TEXT("V"), TEXT("B"));
	Graph->SyncGraphFromDefinition();
	FRigMapperScriptCommentUpdate MoveAway;
	MoveAway.bSetBounds = true;
	MoveAway.X = -100000.0;
	MoveAway.Y = -100000.0;
	MoveAway.Width = 120.0;
	MoveAway.Height = 80.0;
	TestTrue(TEXT("Move the comment away"), URigMapperGraphService::UpdateComment(Definition, CommentResult.AffectedNodeGuid, MoveAway).bSucceeded);
	const FRigMapperScriptCommentList Listed = URigMapperGraphService::ListComments(Definition);
	const FRigMapperScriptCommentInfo* MovedInfo = Listed.Comments.FindByPredicate([&CommentResult](const FRigMapperScriptCommentInfo& Info)
	{
		return Info.Guid == CommentResult.AffectedNodeGuid;
	});
	if (TestNotNull(TEXT("The moved comment is listed"), MovedInfo))
	{
		TestEqual(TEXT("The moved comment encloses nothing"), MovedInfo->EnclosedNodeNames.Num(), 0);
	}
	TestTrue(TEXT("Arrange after moving the comment"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
	TestEqual(TEXT("Layout leaves the moved comment where it was put"), CommentNode->NodePosX, -100000);

	// Membership is the box alone, as the graph editor sees it: a box fitted around B also takes in A beneath it.
	const auto GetEnclosedNames = [&Definition, &CommentResult]()
	{
		const FRigMapperScriptCommentList List = URigMapperGraphService::ListComments(Definition);
		const FRigMapperScriptCommentInfo* Info = List.Comments.FindByPredicate([&CommentResult](const FRigMapperScriptCommentInfo& InInfo)
		{
			return InInfo.Guid == CommentResult.AffectedNodeGuid;
		});
		return Info ? Info->EnclosedNodeNames : TArray<FString>();
	};
	const TArray<URigMapperDefinitionEditorGraphNode*> NodeA = Graph->GetNodesByName({ TEXT("A") }, {}, {}, {});
	const TArray<URigMapperDefinitionEditorGraphNode*> NodeB = Graph->GetNodesByName({ TEXT("B") }, {}, {}, {});
	if (!TestEqual(TEXT("A found"), NodeA.Num(), 1) || !TestEqual(TEXT("B found"), NodeB.Num(), 1))
	{
		return false;
	}
	NodeB[0]->NodePosX = NodeA[0]->NodePosX;
	NodeB[0]->NodePosY = NodeA[0]->NodePosY;
	const FIntRect BoundsBeforeRefit(CommentNode->NodePosX, CommentNode->NodePosY, CommentNode->NodeWidth, CommentNode->NodeHeight);
	FRigMapperScriptCommentUpdate EncloseB;
	EncloseB.bSetEnclosedNodes = true;
	EncloseB.EncloseNames = { TEXT("B") };
	const FRigMapperScriptGraphEditResult RefitB = URigMapperGraphService::UpdateComment(Definition, CommentResult.AffectedNodeGuid, EncloseB);
	TestTrue(TEXT("Refit the comment around B"), RefitB.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The refit names the node beneath B: %s"), *RefitB.Status), RefitB.Status.Contains(TEXT("also covers A")));
	TestTrue(TEXT("The refit comment encloses B and the A beneath it"), GetEnclosedNames() == TArray<FString>({ TEXT("A"), TEXT("B") }));

	// Undo restores the box, and the membership with it; there is no other state to restore.
	TestTrue(TEXT("Undo the refit around B"), PrivateUndo->Undo());
	TestTrue(TEXT("Undoing the refit restores the box"),
		FIntRect(CommentNode->NodePosX, CommentNode->NodePosY, CommentNode->NodeWidth, CommentNode->NodeHeight) == BoundsBeforeRefit);
	TestEqual(TEXT("Undoing the refit restores the empty membership"), GetEnclosedNames().Num(), 0);
	TestTrue(TEXT("Redo the refit around B"), PrivateUndo->Redo());
	TestTrue(TEXT("Redoing the refit encloses A and B again"), GetEnclosedNames() == TArray<FString>({ TEXT("A"), TEXT("B") }));

	TestTrue(TEXT("Rename B"), URigMapperGraphService::RenameNode(Definition, TEXT("B"), TEXT("RenamedB")).bSucceeded);
	TestTrue(TEXT("A renamed node stays enclosed"), GetEnclosedNames() == TArray<FString>({ TEXT("A"), TEXT("RenamedB") }));
	TestTrue(TEXT("Move the renamed node away"),
		URigMapperGraphService::SetNodePosition(Definition, TEXT("RenamedB"), CommentNode->NodePosX - 100000.0, 0.0).bSucceeded);
	TestTrue(TEXT("A node moved out of the box is no longer enclosed"), GetEnclosedNames() == TArray<FString>({ TEXT("A") }));

	// A second rebuild before the deferred layout keeps what the first put in the box, even once a widget measured
	// the node larger than the box.
	{
		URigMapperDefinition* Twice = MakeEmptyDefinition();
		Twice->Inputs = { TEXT("A"), TEXT("B") };
		Twice->Outputs.Add(TEXT("Y"), TEXT("A"));
		URigMapperDefinitionEditorGraph* TwiceGraph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Twice, false);
		if (!TestNotNull(TEXT("Second graph created"), TwiceGraph))
		{
			return false;
		}
		const FRigMapperScriptGraphEditResult TwiceComment = URigMapperGraphService::AddComment(Twice, TEXT("Around A"), { TEXT("A") });
		TestTrue(TEXT("Add the comment around A"), TwiceComment.bSucceeded);
		Twice->Outputs.Add(TEXT("Z"), TEXT("B"));
		TwiceGraph->SyncGraphFromDefinition();
		const TArray<URigMapperDefinitionEditorGraphNode*> FirstRebuild = TwiceGraph->GetNodesByName({ TEXT("A") }, {}, {}, {});
		if (!TestEqual(TEXT("A after the first rebuild"), FirstRebuild.Num(), 1))
		{
			return false;
		}
		FirstRebuild[0]->SetDimensions(FirstRebuild[0]->GetDimensions() + FVector2D(400.0, 200.0));
		// The second rebuild must still know A belongs in the box, so the layout after A's widget measures it again
		// refits the box around A instead of finding A outgrowing it.
		Twice->Outputs.Add(TEXT("W"), TEXT("B"));
		TwiceGraph->SyncGraphFromDefinition();
		const TArray<URigMapperDefinitionEditorGraphNode*> SecondRebuild = TwiceGraph->GetNodesByName({ TEXT("A") }, {}, {}, {});
		if (!TestEqual(TEXT("A after the second rebuild"), SecondRebuild.Num(), 1))
		{
			return false;
		}
		SecondRebuild[0]->SetDimensions(SecondRebuild[0]->GetDimensions() + FVector2D(400.0, 200.0));
		TestTrue(TEXT("Arrange after both rebuilds"), URigMapperGraphService::LayoutNodes(Twice).bSucceeded);
		const FRigMapperScriptCommentList TwiceList = URigMapperGraphService::ListComments(Twice);
		const FRigMapperScriptCommentInfo* TwiceInfo = TwiceList.Comments.FindByPredicate([&TwiceComment](const FRigMapperScriptCommentInfo& Info)
		{
			return Info.Guid == TwiceComment.AffectedNodeGuid;
		});
		if (TestNotNull(TEXT("The comment survives both rebuilds"), TwiceInfo))
		{
			TestEqual(TEXT("After both rebuilds and a layout the comment still encloses A"), TwiceInfo->EnclosedNodeNames,
				TArray<FString>({ TEXT("A") }));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditSchemaLoopsAndRepeatedDriversTest,
	"RigMapper.GraphEdit.SchemaLoopsAndRepeatedDrivers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditSchemaLoopsAndRepeatedDriversTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
	};
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	if (!TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded)
		|| !TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded)
		|| !TestTrue(TEXT("Add SDK"), URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::SDK, TEXT("Remap"))).bSucceeded)
		|| !TestTrue(TEXT("Connect A to Blend"), URigMapperGraphService::Connect(Definition, Link(TEXT("A"), TEXT("Blend"), 0)).bSucceeded)
		|| !TestTrue(TEXT("Connect Blend to Remap"), URigMapperGraphService::Connect(Definition, Link(TEXT("Blend"), TEXT("Remap"), 0)).bSucceeded))
	{
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), Graph))
	{
		return false;
	}
	const URigMapperDefinitionEditorGraphSchema* Schema = Cast<URigMapperDefinitionEditorGraphSchema>(Graph->GetSchema());
	URigMapperDefinitionEditorGraphNode* Blend = Graph->FindFeatureNodeByName(TEXT("Blend"));
	URigMapperDefinitionEditorGraphNode* Remap = Graph->FindFeatureNodeByName(TEXT("Remap"));
	if (!TestNotNull(TEXT("Graph uses the RigMapper schema"), Schema) || !TestNotNull(TEXT("Blend exists"), Blend)
		|| !TestNotNull(TEXT("Remap exists"), Remap) || !TestTrue(TEXT("Blend has an input pin"), Blend->GetInputPins().Num() > 0))
	{
		return false;
	}

	// The schema's loop check was commented out, so a drag in the editor could close Remap -> Blend -> Remap,
	// which overflowed the stack on evaluation. Scripted Connect already refused it.
	const FPinConnectionResponse LoopResponse = Schema->CanCreateConnection(Remap->GetOutputPin(), Blend->GetInputPins()[0]);
	TestEqual(TEXT("Editor drag that closes a loop is disallowed"), LoopResponse.Response, CONNECT_RESPONSE_DISALLOW);
	TestFalse(TEXT("Editor drag that closes a loop is not made"), Schema->TryCreateConnection(Remap->GetOutputPin(), Blend->GetInputPins()[0]));
	TestFalse(TEXT("Scripted loop is still rejected"), URigMapperGraphService::Connect(Definition, Link(TEXT("Remap"), TEXT("Blend"), 0, true)).bSucceeded);

	// Dropping an output onto a node creates the pin and model link before the connection's loop check runs,
	// so a looping drop must be refused up front or the rejected link stays behind as a hidden dependency.
	const int32 BlendPinsBeforeDrop = Blend->Pins.Num();
	Schema->SetPinBeingDroppedOnNode(Remap->GetOutputPin());
	TestNull(TEXT("Dropping a looping output onto a node creates no pin"),
		Schema->DropPinOnNode(Blend, Remap->GetOutputPin()->PinName, Remap->GetOutputPin()->PinType, EGPD_Output));
	Schema->SetPinBeingDroppedOnNode(nullptr);
	TestEqual(TEXT("A refused drop leaves the node's pins unchanged"), Blend->Pins.Num(), BlendPinsBeforeDrop);
	URigMapperDefinition* AfterDrop = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(AfterDrop);
	if (TestEqual(TEXT("One WeightedSum after the refused drop"), AfterDrop->Features.WeightedSums.Num(), 1))
	{
		TestFalse(TEXT("A refused drop leaves no hidden model dependency"), AfterDrop->Features.WeightedSums[0].Inputs.Contains(TEXT("Remap")));
	}
	TArray<FString> DropCycle;
	TestFalse(TEXT("A refused drop leaves no dependency cycle"), AfterDrop->Features.FindDependencyCycle(DropCycle));

	// Editor drags can link one driver to two WeightedSum pins. The compiled map is keyed by driver name,
	// so the weights must sum rather than the last pin silently replacing the first.
	URigMapperDefinitionEditorGraphNode_WeightedSum* BlendSum = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Blend);
	if (!TestNotNull(TEXT("Blend is a WeightedSum node"), BlendSum))
	{
		return false;
	}
	BlendSum->WeightedInputs = { FRigMapperWsInput(TEXT("A"), 0.25), FRigMapperWsInput(TEXT("A"), 0.5) };
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>();
	Graph->ApplyToDefinition(Scratch);
	if (TestEqual(TEXT("One WeightedSum"), Scratch->Features.WeightedSums.Num(), 1))
	{
		const double* Weight = Scratch->Features.WeightedSums[0].Inputs.Find(TEXT("A"));
		if (TestNotNull(TEXT("Repeated driver is compiled"), Weight))
		{
			TestEqual(TEXT("Repeated driver weights are summed"), *Weight, 0.75);
		}
	}

	// The loop guard must not block an ordinary drop.
	URigMapperDefinitionEditorGraphNode* InputA = Graph->FindFeatureNodeByName(TEXT("A"));
	if (TestNotNull(TEXT("Input A exists"), InputA))
	{
		Schema->SetPinBeingDroppedOnNode(InputA->GetOutputPin());
		TestNotNull(TEXT("Dropping a non-looping output onto a node creates a pin"),
			Schema->DropPinOnNode(Blend, InputA->GetOutputPin()->PinName, InputA->GetOutputPin()->PinType, EGPD_Output));
		Schema->SetPinBeingDroppedOnNode(nullptr);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperGraphEditDuplicateFeatureNamesTest,
	"RigMapper.GraphEdit.DuplicateFeatureNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphEditDuplicateFeatureNamesTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphEdit;
	// The patches and comment edits below are transacted; keep them out of the user's undo history. Swapping the
	// transactor mid-transaction would strand that transaction, so an idle editor is required.
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED duplicate feature name coverage: an idle editor is required."));
		return true;
	}
	// The displaced transactor is held strongly, as nothing else may reference it until it is restored.
	const TStrongObjectPtr<UTransactor> PreviousTrans(GEditor->Trans.Get());
	const TStrongObjectPtr<UTransBuffer> PrivateUndo(NewObject<UTransBuffer>());
	PrivateUndo->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateUndo.Get();
	ON_SCOPE_EXIT
	{
		PrivateUndo->Reset(FText::FromString(TEXT("Duplicate feature names test")));
		GEditor->Trans = PreviousTrans.Get();
	};
	// Two features share a name. The runtime evaluates the last of them, so the graph, which holds one node per
	// name, must show that one: writing the graph back then drops only the feature that never had an effect.
	URigMapperDefinition* Definition = MakeEmptyDefinition();
	Definition->Inputs = { TEXT("A") };
	FRigMapperWsFeature Shadowed(TEXT("Dup"));
	Shadowed.Inputs.Add(TEXT("A"), 1.0);
	// Differing only in case still collides: the runtime keys features by FName.
	FRigMapperWsFeature Evaluated(TEXT("dup"));
	Evaluated.Inputs.Add(TEXT("A"), 2.0);
	Definition->Features.WeightedSums = { Shadowed, Evaluated };
	Definition->Outputs.Add(TEXT("Y"), TEXT("Dup"));

	FRigMapperScriptSample SampleA;
	SampleA.Name = TEXT("A");
	SampleA.Value = 1.0;
	// Evaluates the graph once there is one, else the definition.
	const auto EvaluateY = [this, &SampleA](URigMapperDefinition* InDefinition, const TCHAR* InWhat)
	{
		const FRigMapperScriptEvaluateResult Result = URigMapperDefinitionService::EvaluateDefinition(InDefinition, { SampleA });
		TestTrue(*FString::Printf(TEXT("%s: evaluation succeeds: %s"), InWhat, *Result.Status), Result.bSucceeded);
		const FRigMapperScriptSample* Y = Result.Outputs.FindByPredicate([](const FRigMapperScriptSample& Sample)
		{
			return Sample.Name == TEXT("Y");
		});
		TestNotNull(*FString::Printf(TEXT("%s: Y is evaluated"), InWhat), Y);
		return Y ? Y->Value : 0.0;
	};
	const double RuntimeY = EvaluateY(Definition, TEXT("The definition"));
	TestTrue(*FString::Printf(TEXT("The runtime evaluates the last same-named feature, got %f"), RuntimeY), FMath::IsNearlyEqual(RuntimeY, 2.0));

	{
		// Without a graph, a patch edits the definition directly; it must edit the feature the runtime evaluates.
		URigMapperDefinition* Patched = MakeEmptyDefinition();
		Patched->Inputs = { TEXT("A") };
		FRigMapperWsFeature PatchedShadowed(TEXT("Dup"));
		PatchedShadowed.Inputs.Add(TEXT("A"), 1.0);
		FRigMapperWsFeature PatchedEvaluated(TEXT("Dup"));
		PatchedEvaluated.Inputs.Add(TEXT("A"), 2.0);
		Patched->Features.WeightedSums = { PatchedShadowed, PatchedEvaluated };
		Patched->Outputs.Add(TEXT("Y"), TEXT("Dup"));
		FRigMapperGraphPatch WeightPatch;
		WeightPatch.Op = ERigMapperGraphPatchOp::SetNodeWeight;
		WeightPatch.NodeName = TEXT("Dup");
		WeightPatch.InputWeights.Add(TEXT("A"), 5.0);
		FRigMapperGraphPatchBatch Batch;
		Batch.Patches.Add(WeightPatch);
		const FRigMapperGraphPatchBatchResult PatchResult = URigMapperGraphService::ApplyPatchBatch(Patched, Batch);
		TestTrue(TEXT("The weight patch succeeds"), PatchResult.bSucceeded);
		TestNull(TEXT("The patch does not create a graph"), Patched->EditorGraph.Get());
		const double* ShadowedWeight = Patched->Features.WeightedSums[0].Inputs.Find(TEXT("A"));
		const double* EvaluatedWeight = Patched->Features.WeightedSums[1].Inputs.Find(TEXT("A"));
		TestTrue(TEXT("The patch leaves the shadowed feature"), ShadowedWeight && FMath::IsNearlyEqual(*ShadowedWeight, 1.0));
		TestTrue(TEXT("The patch edits the evaluated feature"), EvaluatedWeight && FMath::IsNearlyEqual(*EvaluatedWeight, 5.0));

		FRigMapperGraphPatch RemovePatch;
		RemovePatch.Op = ERigMapperGraphPatchOp::RemoveNode;
		RemovePatch.NodeName = TEXT("Dup");
		FRigMapperGraphPatchBatch RemoveBatch;
		RemoveBatch.Patches.Add(RemovePatch);
		TestFalse(TEXT("Removing one of several same-named features is refused"),
			URigMapperGraphService::ApplyPatchBatch(Patched, RemoveBatch).bSucceeded);
		if (!TestEqual(TEXT("The refused removal keeps both features"), Patched->Features.WeightedSums.Num(), 2))
		{
			return false;
		}

		// A case variant shadows the exact name too: the runtime keys features by FName.
		Patched->Features.WeightedSums[1].Name = TEXT("dup");
		TestFalse(TEXT("A patch on a feature a case variant shadows is refused"),
			URigMapperGraphService::ApplyPatchBatch(Patched, Batch).bSucceeded);
		const double* StillShadowedWeight = Patched->Features.WeightedSums[0].Inputs.Find(TEXT("A"));
		TestTrue(TEXT("The refused patch leaves the shadowed feature"), StillShadowedWeight && FMath::IsNearlyEqual(*StillShadowedWeight, 1.0));

		// Adding a case variant would take over every reference to the existing feature.
		FRigMapperGraphPatch AddPatch;
		AddPatch.Op = ERigMapperGraphPatchOp::AddNode;
		AddPatch.NodeName = TEXT("DUP");
		AddPatch.NodeType = ERigMapperFeatureType::WeightedSum;
		AddPatch.InputWeights.Add(TEXT("A"), 1.0);
		FRigMapperGraphPatchBatch AddBatch;
		AddBatch.Patches.Add(AddPatch);
		TestFalse(TEXT("Adding a case variant of a feature name is refused"),
			URigMapperGraphService::ApplyPatchBatch(Patched, AddBatch).bSucceeded);
		TestEqual(TEXT("The refused add leaves the features"), Patched->Features.WeightedSums.Num(), 2);
	}

	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	if (!TestNotNull(TEXT("Graph created"), Graph))
	{
		return false;
	}
	const TArray<URigMapperDefinitionEditorGraphNode*> DupNodes = Graph->GetNodesByName({}, { TEXT("Dup") }, {}, {});
	if (!TestEqual(TEXT("One node holds the shared name"), DupNodes.Num(), 1))
	{
		return false;
	}
	const URigMapperDefinitionEditorGraphNode_WeightedSum* DupNode = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(DupNodes[0]);
	if (TestNotNull(TEXT("The node is a weighted sum"), DupNode) && TestEqual(TEXT("The node has one input"), DupNode->WeightedInputs.Num(), 1))
	{
		TestEqual(TEXT("The node shows the evaluated feature"), DupNode->WeightedInputs[0].Weight, 2.0);
	}
	TestTrue(TEXT("The graph evaluates as the definition does"), FMath::IsNearlyEqual(EvaluateY(Definition, TEXT("The graph")), RuntimeY));

	// Undoing a comment edit recomputes the sync state. The graph cannot hold the shadowed feature, but that alone
	// must not mark it out of sync, or a save would apply it and drop the feature without any mapping edit. The
	// names match exactly here: a node takes the referenced spelling, so a case variant is a real rename.
	{
		URigMapperDefinition* Exact = MakeEmptyDefinition();
		Exact->Inputs = { TEXT("A") };
		FRigMapperWsFeature ExactEvaluated(TEXT("Dup"));
		ExactEvaluated.Inputs.Add(TEXT("A"), 2.0);
		Exact->Features.WeightedSums = { Shadowed, ExactEvaluated };
		Exact->Outputs.Add(TEXT("Y"), TEXT("Dup"));
		const URigMapperDefinitionEditorGraph* ExactGraph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Exact, false);
		const FRigMapperScriptGraphEditResult Added = URigMapperGraphService::AddComment(Exact, TEXT("Note"), { TEXT("Dup") });
		if (TestNotNull(TEXT("Exact graph created"), ExactGraph)
			&& TestTrue(*FString::Printf(TEXT("AddComment succeeds: %s"), *Added.Status), Added.bSucceeded))
		{
			TestTrue(TEXT("RemoveComment succeeds"), URigMapperGraphService::RemoveComment(Exact, Added.AffectedNodeGuid).bSucceeded);
			// The buffer itself, not the editor command, which would first commit any pending edit elsewhere.
			TestTrue(TEXT("The removal is undone"), PrivateUndo->Undo());
			TestTrue(TEXT("Undo restores the comment"), ExactGraph->Nodes.ContainsByPredicate([&Added](const UEdGraphNode* InNode)
			{
				return InNode && InNode->NodeGuid == Added.AffectedNodeGuid;
			}));
			TestFalse(TEXT("Undoing a comment removal leaves the graph in sync"), ExactGraph->IsDefinitionOutOfSync());
			TestEqual(TEXT("The definition keeps the shadowed feature"), Exact->Features.WeightedSums.Num(), 2);
		}
	}

	Graph->ApplyToDefinition();
	if (TestEqual(TEXT("Writing the graph back keeps one feature"), Definition->Features.WeightedSums.Num(), 1))
	{
		const double* Weight = Definition->Features.WeightedSums[0].Inputs.Find(TEXT("A"));
		TestTrue(TEXT("The kept feature is the evaluated one"), Weight && FMath::IsNearlyEqual(*Weight, 2.0));
	}
	// A copy without the graph, so the written definition itself is evaluated.
	URigMapperDefinition* Written = DuplicateObject<URigMapperDefinition>(Definition, GetTransientPackage());
	Written->EditorGraph = nullptr;
	TestTrue(TEXT("The written definition evaluates as before"), FMath::IsNearlyEqual(EvaluateY(Written, TEXT("The written definition")), RuntimeY));
	return true;
}

#endif
