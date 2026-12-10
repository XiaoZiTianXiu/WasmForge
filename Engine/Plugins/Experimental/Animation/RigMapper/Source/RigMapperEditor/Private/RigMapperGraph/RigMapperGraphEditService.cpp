// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperGraph/RigMapperGraphEditService.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "GraphEditor.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphSchema.h"
#include "RigMapperGraphScriptTypes.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "RigMapperGraphEditService"

namespace UE::RigMapper::GraphEdit::Private
{
	/**
	 * Node positions end up in int32 NodePosX/NodePosY, but AddNode routes them through FVector2f, where
	 * MAX_int32 rounds up past the int32 range. 2^24 is the largest bound at which float holds every integer.
	 */
	static constexpr double MaxNodeCoordinate = 16777216.0;

	static bool IsValidNodePosition(double InX, double InY)
	{
		return FMath::IsFinite(InX) && FMath::IsFinite(InY)
			&& FMath::Abs(InX) <= MaxNodeCoordinate && FMath::Abs(InY) <= MaxNodeCoordinate;
	}

	/**
	 * Rewires one input pin of a bulk-edited node to InSource, or clears it when InSource is null.
	 * The setters preflight everything the schema checks (a source with an output pin, no self-link or
	 * cycle) before mutating, and a failure here could not be rolled back, so a refusal is an invariant
	 * violation rather than a user error.
	 */
	static void LinkInputPin(const URigMapperDefinitionEditorGraphSchema& InSchema, URigMapperDefinitionEditorGraphNode& InNode,
		UEdGraphPin& InPin, URigMapperDefinitionEditorGraphNode* InSource)
	{
		InPin.BreakAllPinLinks();
		if (!InSource)
		{
			InNode.RelinkFeature(TEXT(""), &InPin);
			return;
		}
		const bool bLinked = InSchema.TryCreateConnection(InSource->GetOutputPin(), &InPin);
		ensureMsgf(bLinked, TEXT("RigMapper schema refused a preflighted link from '%s' into '%s'."), *InSource->NodeName, *InNode.NodeName);
	}

	/**
	 * Adds every node named InName to InOutNodes. An input or feature may share its name with an output; a
	 * comment encloses both rather than refusing the name, since either node alone cannot be named.
	 */
	static bool AddNodesToEnclose(const URigMapperDefinitionEditorGraph& InGraph, const FString& InName, TArray<UEdGraphNode*>& InOutNodes,
		FString& OutError)
	{
		// Checked first: a definition may hold an unnamed input, which the scan below would otherwise match.
		if (InName.IsEmpty())
		{
			OutError = TEXT("Node name is empty.");
			return false;
		}
		bool bFound = false;
		for (UEdGraphNode* Node : InGraph.Nodes)
		{
			const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
			if (RigMapperNode && RigMapperNode->NodeName.Equals(InName, ESearchCase::CaseSensitive))
			{
				InOutNodes.AddUnique(Node);
				bFound = true;
			}
		}
		if (!bFound)
		{
			OutError = FString::Printf(TEXT("No node named '%s'."), *InName);
		}
		return bFound;
	}

	/**
	 * InStatus, naming any nodes the box fitted around InRequested also covers. Membership is the box, as the graph
	 * editor sees it when the comment is dragged, so those nodes are enclosed too.
	 */
	static FString DescribeFittedComment(const URigMapperDefinitionEditorGraph& InGraph, const UEdGraphNode_Comment& InComment,
		const TArray<UEdGraphNode*>& InRequested, const TCHAR* InStatus)
	{
		TArray<FString> CoveredNames;
		for (const UEdGraphNode* Node : InGraph.Nodes)
		{
			const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
			if (!RigMapperNode || InRequested.Contains(Node)
				|| !URigMapperDefinitionEditorGraphSchema::IsNodeUnderComment(InComment, *RigMapperNode))
			{
				continue;
			}
			// Case-sensitive, as EncloseNames matches.
			const bool bListed = CoveredNames.ContainsByPredicate([RigMapperNode](const FString& Name)
			{
				return Name.Equals(RigMapperNode->NodeName, ESearchCase::CaseSensitive);
			});
			if (!bListed)
			{
				CoveredNames.Add(RigMapperNode->NodeName);
			}
		}
		if (CoveredNames.IsEmpty())
		{
			return InStatus;
		}
		CoveredNames.Sort([](const FString& InA, const FString& InB)
		{
			return InA.Compare(InB, ESearchCase::CaseSensitive) < 0;
		});
		return FString::Printf(TEXT("%s The box also covers %s, so they are enclosed too; move them out with SetNodePosition to exclude them."),
			InStatus, *FString::Join(CoveredNames, TEXT(", ")));
	}
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::Fail(const FString& InError)
{
	FResult Result;
	Result.Error = InError;
	return Result;
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::Ok(URigMapperDefinitionEditorGraphNode* InNode, const FString& InStatus)
{
	FResult Result;
	Result.bSucceeded = true;
	Result.Error = InStatus;
	if (InNode)
	{
		Result.NodeName = InNode->NodeName;
		Result.NodeGuid = InNode->NodeGuid;
	}
	return Result;
}

URigMapperDefinitionEditorGraph* FRigMapperGraphEditService::PrepareWrite(URigMapperDefinition* InDefinition, FResult& OutFailure)
{
	if (!InDefinition)
	{
		OutFailure = Fail(TEXT("No RigMapper definition was given."));
		return nullptr;
	}
	// Checked before the graph is looked up, which can create one on the definition.
	FString AccessError;
	if (!UE::RigMapper::AssetAccess::CanEditAsset(*InDefinition, AccessError))
	{
		OutFailure = Fail(AccessError);
		return nullptr;
	}
	// A rejected edit must not dirty the package; a committed edit dirties it through Modify.
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(InDefinition, false);
	if (!Graph)
	{
		OutFailure = Fail(TEXT("The definition has no editor graph."));
		return nullptr;
	}
	if (Graph->HasSyncConflictWithDefinition())
	{
		OutFailure = Fail(TEXT("The definition changed outside the graph while the graph has unapplied edits. Resolve that conflict before editing."));
		return nullptr;
	}
	return Graph;
}

URigMapperDefinitionEditorGraph* FRigMapperGraphEditService::PrepareCommentWrite(URigMapperDefinition* InDefinition, FResult& OutFailure)
{
	// Before the graph is looked up: the lookup brings a stale graph up to date, which a refused edit must not do.
	FString AccessError;
	if (InDefinition && !UE::RigMapper::AssetAccess::CanEditAsset(*InDefinition, AccessError))
	{
		OutFailure = Fail(AccessError);
		return nullptr;
	}
	// Creating the graph here would outlive a failed lookup and switch later patch batches to the graph-backed path.
	if (InDefinition && !UE::RigMapper::EditorGraph::FindInitializedGraph(InDefinition))
	{
		OutFailure = Fail(TEXT("The definition has no editor graph, so it has no comments."));
		return nullptr;
	}
	return PrepareWrite(InDefinition, OutFailure);
}

URigMapperDefinitionEditorGraphNode* FRigMapperGraphEditService::FindNodeExact(
	URigMapperDefinitionEditorGraph& InGraph, const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Node name is empty.");
		return nullptr;
	}
	URigMapperDefinitionEditorGraphNode* Found = nullptr;
	for (UEdGraphNode* Node : InGraph.Nodes)
	{
		URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
		if (!RigMapperNode || !RigMapperNode->NodeName.Equals(InName, ESearchCase::CaseSensitive))
		{
			continue;
		}
		if (Found)
		{
			OutError = FString::Printf(
				TEXT("Node name '%s' is not unique (used by both a feature/input and an output node; rename one first)."),
				*InName);
			return nullptr;
		}
		Found = RigMapperNode;
	}
	if (!Found)
	{
		OutError = FString::Printf(TEXT("No node named '%s'."), *InName);
	}
	return Found;
}

// Connection sources come from the feature/input namespace (outputs have no output pin).
URigMapperDefinitionEditorGraphNode* FRigMapperGraphEditService::FindSourceNode(
	URigMapperDefinitionEditorGraph& InGraph, const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Node name is empty.");
		return nullptr;
	}
	if (URigMapperDefinitionEditorGraphNode* Node = InGraph.FindFeatureNodeByName(InName))
	{
		return Node;
	}
	OutError = FString::Printf(TEXT("No input or feature node named '%s'."), *InName);
	return nullptr;
}

// Connection destinations are features or outputs. An input of the same name is not a valid
// destination, so an input/output name pair resolves to the output rather than failing on the input.
URigMapperDefinitionEditorGraphNode* FRigMapperGraphEditService::FindDestinationNode(
	URigMapperDefinitionEditorGraph& InGraph, const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Node name is empty.");
		return nullptr;
	}
	URigMapperDefinitionEditorGraphNode* Feature = InGraph.FindFeatureNodeByName(InName);
	URigMapperDefinitionEditorGraphNode* Output = InGraph.FindOutputNodeByName(InName);
	if (Feature && Feature->GetNodeType() == ERigMapperFeatureType::Input && Output)
	{
		return Output;
	}
	if (Feature && Output && Feature->GetNodeType() != ERigMapperFeatureType::Input)
	{
		OutError = FString::Printf(
			TEXT("Node name '%s' is used by both a feature and an output node; rename one first."), *InName);
		return nullptr;
	}
	if (URigMapperDefinitionEditorGraphNode* Node = Feature ? Feature : Output)
	{
		return Node;
	}
	OutError = FString::Printf(TEXT("No node named '%s'."), *InName);
	return nullptr;
}

bool FRigMapperGraphEditService::WouldCreateCycle(
	const URigMapperDefinitionEditorGraphNode& InFrom, const URigMapperDefinitionEditorGraphNode& InTo)
{
	if (&InFrom == &InTo)
	{
		return true;
	}
	TArray<const URigMapperDefinitionEditorGraphNode*> Stack;
	TSet<const URigMapperDefinitionEditorGraphNode*> Visited;
	Stack.Add(&InTo);
	while (Stack.Num() > 0)
	{
		const URigMapperDefinitionEditorGraphNode* Current = Stack.Last();
		Stack.SetNum(Stack.Num() - 1, EAllowShrinking::No);
		if (Visited.Contains(Current))
		{
			continue;
		}
		Visited.Add(Current);
		if (Current == &InFrom)
		{
			return true;
		}
		if (const UEdGraphPin* OutPin = Current->GetOutputPin())
		{
			for (const UEdGraphPin* Linked : OutPin->LinkedTo)
			{
				if (const URigMapperDefinitionEditorGraphNode* Downstream =
					Cast<URigMapperDefinitionEditorGraphNode>(Linked->GetOwningNode()))
				{
					if (!Visited.Contains(Downstream))
					{
						Stack.Add(Downstream);
					}
				}
			}
		}
	}
	return false;
}

void FRigMapperGraphEditService::Notify(URigMapperDefinitionEditorGraph& InGraph)
{
	InGraph.MarkDefinitionOutOfSync();
	InGraph.NotifyGraphChanged();
	InGraph.OnGraphStructureUpdated.Broadcast();
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::AddNode(
	URigMapperDefinition* InDefinition, const FRigMapperScriptNodeSpec& InSpec)
{
	if (InSpec.NodeType == ERigMapperFeatureType::Invalid)
	{
		return Fail(TEXT("NodeType is Invalid."));
	}
	if (InSpec.bHasPosition && !UE::RigMapper::GraphEdit::Private::IsValidNodePosition(InSpec.PositionX, InSpec.PositionY))
	{
		return Fail(TEXT("Node positions must be finite and within +/-16777216."));
	}
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	if (!InSpec.Name.IsEmpty())
	{
		// Namespaces are feature/input vs output/null-output, and each map compares case-insensitively,
		// so a pass-through pair (input 'jaw' -> output 'jaw') is legal but 'Jaw' beside 'jaw' is not.
		const bool bIsOutputNode = InSpec.NodeType == ERigMapperFeatureType::Output
			|| InSpec.NodeType == ERigMapperFeatureType::NullOutput;
		const URigMapperDefinitionEditorGraphNode* Existing = bIsOutputNode
			? Graph->FindOutputNodeByName(InSpec.Name)
			: Graph->FindFeatureNodeByName(InSpec.Name);
		if (Existing)
		{
			return Fail(FString::Printf(TEXT("A node named '%s' already exists (names are case-insensitive)."), *InSpec.Name));
		}
	}
	FVector2f Location = FVector2f::ZeroVector;
	if (InSpec.bHasPosition)
	{
		Location = FVector2f(static_cast<float>(InSpec.PositionX), static_cast<float>(InSpec.PositionY));
	}
	else
	{
		const FVector2D Slot = Graph->GetNextNodeSlotPosition(InSpec.NodeType);
		Location = FVector2f(Slot);
	}
	FScopedTransaction Transaction(LOCTEXT("AddNode", "Add RigMapper Node"));
	Graph->Modify();
	URigMapperDefinitionEditorGraphNode* Node = Graph->CreateGraphNode(InSpec.NodeType, nullptr, Location, false, InSpec.Name);
	if (!Node)
	{
		// Nothing mutated; drop the recorded Modify snapshot so failure leaves no undo entry.
		Transaction.Cancel();
		return Fail(InSpec.Name.IsEmpty()
			? TEXT("Failed to create the node.")
			: FString::Printf(TEXT("A node named '%s' already exists."), *InSpec.Name));
	}
	return Ok(Node, TEXT("Created node."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::RemoveNode(URigMapperDefinition* InDefinition, const FString& InName)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	FScopedTransaction Transaction(LOCTEXT("RemoveNode", "Remove RigMapper Node"));
	TArray<UEdGraphNode*> Nodes;
	Nodes.Add(Node);
	Graph->RemoveNodes(Nodes);
	FResult Result;
	Result.bSucceeded = true;
	Result.Error = TEXT("Removed node.");
	Result.NodeName = InName;
	return Result;
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::RenameNode(
	URigMapperDefinition* InDefinition, const FString& InOldName, const FString& InNewName)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	if (InNewName.IsEmpty())
	{
		return Fail(TEXT("The new name is empty."));
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InOldName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	// The lookup maps hash and compare FString keys case-insensitively, so the collision check must
	// too, and it must stay inside the renamed node's own namespace (feature/input vs output).
	const bool bIsOutputNode = Node->GetNodeType() == ERigMapperFeatureType::Output
		|| Node->GetNodeType() == ERigMapperFeatureType::NullOutput;
	URigMapperDefinitionEditorGraphNode* Collision = bIsOutputNode
		? Graph->FindOutputNodeByName(InNewName)
		: Graph->FindFeatureNodeByName(InNewName);
	if (Collision && Collision != Node)
	{
		return Fail(FString::Printf(TEXT("A node named '%s' already exists (names are case-insensitive)."), *InNewName));
	}
	FScopedTransaction Transaction(LOCTEXT("RenameNode", "Rename RigMapper Node"));
	// The graph joins node-only edits so its PostEditUndo rebuilds the name maps and the unapplied-edits
	// flag on undo; without an open editor nothing else repairs them.
	Graph->Modify();
	Node->Modify();
	const FString Previous = Node->NodeName;
	Node->NodeName = InNewName;
	if (Node->GetNodeType() != ERigMapperFeatureType::Output && Node->GetNodeType() != ERigMapperFeatureType::NullOutput)
	{
		if (UEdGraphPin* OutPin = Node->GetOutputPin())
		{
			for (UEdGraphPin* LinkedPin : OutPin->LinkedTo)
			{
				if (URigMapperDefinitionEditorGraphNode* LinkedNode =
					Cast<URigMapperDefinitionEditorGraphNode>(LinkedPin->GetOwningNode()))
				{
					LinkedNode->RelinkFeature(InNewName, LinkedPin);
				}
			}
		}
	}
	Graph->UpdateNodeNameInMap(Previous, InNewName, Node->GetNodeType());
	Node->UpdateNodeFields();
	Notify(*Graph);
	return Ok(Node, TEXT("Renamed node."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::Connect(
	URigMapperDefinition* InDefinition, const FRigMapperScriptLinkSpec& InLink)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* FromNode = FindSourceNode(*Graph, InLink.FromName, Error);
	if (!FromNode)
	{
		return Fail(Error);
	}
	URigMapperDefinitionEditorGraphNode* ToNode = FindDestinationNode(*Graph, InLink.ToName, Error);
	if (!ToNode)
	{
		return Fail(Error);
	}
	UEdGraphPin* FromPin = FromNode->GetOutputPin();
	if (!FromPin)
	{
		return Fail(FString::Printf(TEXT("Node '%s' has no output pin."), *InLink.FromName));
	}
	const ERigMapperFeatureType ToType = ToNode->GetNodeType();
	if (ToType == ERigMapperFeatureType::Input)
	{
		return Fail(TEXT("Input nodes cannot be connection destinations."));
	}
	if (WouldCreateCycle(*FromNode, *ToNode))
	{
		return Fail(TEXT("That connection would create a cycle."));
	}
	const bool bCanAppend = ToType == ERigMapperFeatureType::WeightedSum
		|| ToType == ERigMapperFeatureType::MathOp
		|| ToType == ERigMapperFeatureType::Multiply;
	UEdGraphPin* ToPin = nullptr;
	bool bAppend = false;
	if (InLink.InputIndex == INDEX_NONE)
	{
		if (bCanAppend)
		{
			bAppend = true;
		}
		else if (ToNode->GetInputPins().Num() > 0)
		{
			ToPin = ToNode->GetInputPins()[0];
		}
		else
		{
			return Fail(FString::Printf(TEXT("Node '%s' has no input pin."), *InLink.ToName));
		}
	}
	else if (!ToNode->GetInputPins().IsValidIndex(InLink.InputIndex))
	{
		return Fail(FString::Printf(TEXT("Node '%s' has no input pin %d."), *InLink.ToName, InLink.InputIndex));
	}
	else
	{
		ToPin = ToNode->GetInputPins()[InLink.InputIndex];
	}
	if (ToPin && ToPin->LinkedTo.Num() > 0)
	{
		const URigMapperDefinitionEditorGraphNode* Existing =
			Cast<URigMapperDefinitionEditorGraphNode>(ToPin->LinkedTo[0]->GetOwningNode());
		if (Existing && Existing->NodeName.Equals(InLink.FromName, ESearchCase::CaseSensitive))
		{
			return Ok(ToNode, TEXT("Already connected."));
		}
		if (!InLink.bReplaceExisting)
		{
			return Fail(FString::Printf(
				TEXT("Input %d of '%s' is occupied by '%s'. Pass bReplaceExisting=true to replace it."),
				InLink.InputIndex < 0 ? 0 : InLink.InputIndex,
				*InLink.ToName,
				Existing ? *Existing->NodeName : TEXT("unknown")));
		}
	}
	if (bAppend && ToType == ERigMapperFeatureType::WeightedSum)
	{
		// The append path creates a fresh pin, so the occupied-pin check above cannot see an existing
		// link from this source. WeightedSum inputs compile to a name-keyed map, so a second append of
		// the same driver would collapse into one entry. Multiply and MathOp inputs are ordered arrays
		// where a repeated driver is meaningful (A x A), so they always append.
		for (UEdGraphPin* InputPin : ToNode->GetInputPins())
		{
			if (InputPin->LinkedTo.Num() > 0
				&& Cast<URigMapperDefinitionEditorGraphNode>(InputPin->LinkedTo[0]->GetOwningNode()) == FromNode)
			{
				return Ok(ToNode, TEXT("Already connected."));
			}
		}
	}
	const URigMapperDefinitionEditorGraphSchema* Schema = Cast<URigMapperDefinitionEditorGraphSchema>(Graph->GetSchema());
	if (!Schema)
	{
		return Fail(TEXT("The graph has no RigMapper schema."));
	}
	if (bAppend)
	{
		FText DropError;
		if (!Schema->SupportsDropPinOnNode(ToNode, FromPin->PinType, EGPD_Output, DropError))
		{
			return Fail(DropError.IsEmpty() ? TEXT("Cannot append an input pin on that node.") : DropError.ToString());
		}
	}
	else
	{
		const FPinConnectionResponse Response = Schema->CanCreateConnection(FromPin, ToPin);
		if (Response.Response == CONNECT_RESPONSE_DISALLOW)
		{
			return Fail(Response.Message.IsEmpty() ? TEXT("The schema refused the connection.") : Response.Message.ToString());
		}
	}
	FScopedTransaction Transaction(LOCTEXT("Connect", "Connect RigMapper Nodes"));
	Graph->Modify();
	FromNode->Modify();
	ToNode->Modify();
	if (bAppend)
	{
		ToPin = ToNode->CreateInputPin();
	}
	if (!Schema->TryCreateConnection(FromPin, ToPin))
	{
		if (bAppend && ToPin)
		{
			ToNode->RemoveInputPin(ToPin);
		}
		// The pin was restored; drop the recorded Modify snapshots so failure leaves no undo entry.
		Transaction.Cancel();
		return Fail(TEXT("The schema refused the connection."));
	}
	Notify(*Graph);
	return Ok(ToNode, TEXT("Connected."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::Disconnect(
	URigMapperDefinition* InDefinition, const FString& InToName, int32 InInputIndex)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* ToNode = FindDestinationNode(*Graph, InToName, Error);
	if (!ToNode)
	{
		return Fail(Error);
	}
	if (!ToNode->GetInputPins().IsValidIndex(InInputIndex))
	{
		return Fail(FString::Printf(TEXT("Node '%s' has no input pin %d."), *InToName, InInputIndex));
	}
	UEdGraphPin* ToPin = ToNode->GetInputPins()[InInputIndex];
	FScopedTransaction Transaction(LOCTEXT("Disconnect", "Disconnect RigMapper Node"));
	Graph->Modify();
	ToNode->Modify();
	ToPin->BreakAllPinLinks();
	ToNode->RelinkFeature(TEXT(""), ToPin);
	Notify(*Graph);
	return Ok(ToNode, TEXT("Disconnected."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::SetNodePosition(
	URigMapperDefinition* InDefinition, const FString& InName, double InX, double InY)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	if (!UE::RigMapper::GraphEdit::Private::IsValidNodePosition(InX, InY))
	{
		return Fail(TEXT("Node positions must be finite and within +/-16777216."));
	}
	FScopedTransaction Transaction(LOCTEXT("MoveNode", "Move RigMapper Node"));
	Node->Modify();
	Node->NodePosX = static_cast<int32>(InX);
	Node->NodePosY = static_cast<int32>(InY);
	Graph->NotifyGraphChanged();
	return Ok(Node, TEXT("Moved node."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::SetWeightedSum(
	URigMapperDefinition* InDefinition, const FString& InName,
	const TArray<FRigMapperScriptWeightedInput>& InInputs, bool bSetRange, const FRigMapperFeatureRange& InRange)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	URigMapperDefinitionEditorGraphNode_WeightedSum* WsNode = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node);
	if (!WsNode)
	{
		return Fail(FString::Printf(TEXT("Node '%s' is not a WeightedSum."), *InName));
	}
	if (InInputs.Num() < 1)
	{
		return Fail(TEXT("A WeightedSum needs at least one input."));
	}
	for (const FRigMapperScriptWeightedInput& Input : InInputs)
	{
		if (!FMath::IsFinite(Input.Weight))
		{
			return Fail(TEXT("WeightedSum weights must be finite."));
		}
	}
	if (bSetRange && ((InRange.bHasLowerBound && !FMath::IsFinite(InRange.LowerBound))
		|| (InRange.bHasUpperBound && !FMath::IsFinite(InRange.UpperBound))))
	{
		return Fail(TEXT("WeightedSum range bounds must be finite."));
	}
	if (bSetRange && InRange.bHasLowerBound && InRange.bHasUpperBound && InRange.LowerBound > InRange.UpperBound)
	{
		return Fail(TEXT("WeightedSum range lower bound is above the upper bound."));
	}
	{
		// The compiled feature stores inputs in a name-keyed map, and FString keys compare
		// case-insensitively, so a duplicate name would silently keep only the last weight.
		TSet<FString> SeenNames;
		for (const FRigMapperScriptWeightedInput& Input : InInputs)
		{
			if (!Input.Name.IsEmpty() && SeenNames.Contains(Input.Name))
			{
				return Fail(FString::Printf(TEXT("WeightedSum input '%s' is listed twice."), *Input.Name));
			}
			SeenNames.Add(Input.Name);
		}
	}
	// Preflight every named source before mutating: a missing driver, a missing output pin or a
	// cycle must reject the whole edit, not the link that happens to be processed last.
	for (const FRigMapperScriptWeightedInput& Input : InInputs)
	{
		if (Input.Name.IsEmpty())
		{
			continue;
		}
		URigMapperDefinitionEditorGraphNode* Source = FindSourceNode(*Graph, Input.Name, Error);
		if (!Source)
		{
			return Fail(Error);
		}
		if (!Source->GetOutputPin())
		{
			return Fail(FString::Printf(TEXT("Node '%s' has no output pin."), *Input.Name));
		}
		if (WouldCreateCycle(*Source, *WsNode))
		{
			return Fail(FString::Printf(TEXT("Connecting '%s' into '%s' would create a cycle."), *Input.Name, *InName));
		}
	}
	const URigMapperDefinitionEditorGraphSchema* Schema = Cast<URigMapperDefinitionEditorGraphSchema>(Graph->GetSchema());
	if (!Schema)
	{
		return Fail(TEXT("The graph has no RigMapper schema."));
	}
	FScopedTransaction Transaction(LOCTEXT("SetWeightedSum", "Edit RigMapper WeightedSum"));
	Graph->Modify();
	WsNode->Modify();
	WsNode->WeightedInputs.Reset();
	for (const FRigMapperScriptWeightedInput& Input : InInputs)
	{
		WsNode->WeightedInputs.Add(FRigMapperWsInput(Input.Name, Input.Weight));
	}
	if (bSetRange)
	{
		WsNode->Range = InRange;
	}
	while (WsNode->GetInputPins().Num() < InInputs.Num())
	{
		WsNode->CreateInputPin();
	}
	while (WsNode->GetInputPins().Num() > FMath::Max(WsNode->GetMinInputPinCount(), InInputs.Num()))
	{
		WsNode->RemoveInputPin(WsNode->GetInputPins().Last());
	}
	for (int32 Index = 0; Index < InInputs.Num() && Index < WsNode->GetInputPins().Num(); ++Index)
	{
		URigMapperDefinitionEditorGraphNode* Source = InInputs[Index].Name.IsEmpty()
			? nullptr
			: FindSourceNode(*Graph, InInputs[Index].Name, Error);
		ensureMsgf(Source || InInputs[Index].Name.IsEmpty(), TEXT("Preflighted WeightedSum source '%s' disappeared."), *InInputs[Index].Name);
		UE::RigMapper::GraphEdit::Private::LinkInputPin(*Schema, *WsNode, *WsNode->GetInputPins()[Index], Source);
	}
	WsNode->UpdateNodeFields();
	Notify(*Graph);
	return Ok(WsNode, TEXT("Updated WeightedSum."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::SetSdkKeys(
	URigMapperDefinition* InDefinition, const FString& InName, const TArray<FRigMapperSdkKey>& InKeys)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	URigMapperDefinitionEditorGraphNode_SDK* SdkNode = Cast<URigMapperDefinitionEditorGraphNode_SDK>(Node);
	if (!SdkNode)
	{
		return Fail(FString::Printf(TEXT("Node '%s' is not an SDK."), *InName));
	}
	if (InKeys.Num() < 2)
	{
		return Fail(TEXT("An SDK needs at least two keys."));
	}
	for (const FRigMapperSdkKey& Key : InKeys)
	{
		if (!FMath::IsFinite(Key.In) || !FMath::IsFinite(Key.Out))
		{
			return Fail(TEXT("SDK keys must be finite."));
		}
	}
	TArray<FRigMapperSdkKey> SortedKeys = InKeys;
	SortedKeys.Sort([](const FRigMapperSdkKey& Left, const FRigMapperSdkKey& Right)
	{
		return Left.In < Right.In;
	});
	// Match definition validation, which requires strictly increasing In values: closely spaced but
	// distinct keys are a valid narrow transition, only an exact repeat is ambiguous.
	for (int32 Index = 1; Index < SortedKeys.Num(); ++Index)
	{
		if (SortedKeys[Index].In == SortedKeys[Index - 1].In)
		{
			return Fail(TEXT("SDK keys must not share an In value."));
		}
	}
	FScopedTransaction Transaction(LOCTEXT("SetSdkKeys", "Edit RigMapper SDK Keys"));
	Graph->Modify();
	SdkNode->Modify();
	SdkNode->Keys = MoveTemp(SortedKeys);
	SdkNode->UpdateNodeFields();
	Notify(*Graph);
	return Ok(SdkNode, TEXT("Updated SDK keys."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::SetMathOp(
	URigMapperDefinition* InDefinition, const FString& InName,
	ERigMapperMathOperation InOperation, const TArray<FRigMapperScriptMathOperand>& InOperands)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	URigMapperDefinitionEditorGraphNode* Node = FindNodeExact(*Graph, InName, Error);
	if (!Node)
	{
		return Fail(Error);
	}
	URigMapperDefinitionEditorGraphNode_MathOp* MathNode = Cast<URigMapperDefinitionEditorGraphNode_MathOp>(Node);
	if (!MathNode)
	{
		return Fail(FString::Printf(TEXT("Node '%s' is not a MathOp."), *InName));
	}
	const int32 MinOperands = FRigMapperMathFeature::GetMinInputCount(InOperation);
	if (InOperands.Num() < MinOperands)
	{
		return Fail(FString::Printf(TEXT("This MathOp needs at least %d operands."), MinOperands));
	}
	const int32 MaxOperands = FRigMapperMathFeature::GetMaxInputCount(InOperation);
	if (InOperands.Num() > MaxOperands)
	{
		return Fail(FString::Printf(TEXT("This MathOp accepts at most %d operands."), MaxOperands));
	}
	for (const FRigMapperScriptMathOperand& Operand : InOperands)
	{
		if (!FMath::IsFinite(Operand.ConstantValue))
		{
			return Fail(TEXT("MathOp constants must be finite."));
		}
	}
	for (const FRigMapperScriptMathOperand& Operand : InOperands)
	{
		if (Operand.NodeName.IsEmpty())
		{
			continue;
		}
		URigMapperDefinitionEditorGraphNode* Source = FindSourceNode(*Graph, Operand.NodeName, Error);
		if (!Source)
		{
			return Fail(Error);
		}
		if (!Source->GetOutputPin())
		{
			return Fail(FString::Printf(TEXT("Node '%s' has no output pin."), *Operand.NodeName));
		}
		if (WouldCreateCycle(*Source, *MathNode))
		{
			return Fail(FString::Printf(TEXT("Connecting '%s' into '%s' would create a cycle."), *Operand.NodeName, *InName));
		}
	}
	const URigMapperDefinitionEditorGraphSchema* Schema = Cast<URigMapperDefinitionEditorGraphSchema>(Graph->GetSchema());
	if (!Schema)
	{
		return Fail(TEXT("The graph has no RigMapper schema."));
	}
	FScopedTransaction Transaction(LOCTEXT("SetMathOp", "Edit RigMapper MathOp"));
	Graph->Modify();
	MathNode->Modify();
	MathNode->Operation = InOperation;
	MathNode->Inputs.Reset();
	for (const FRigMapperScriptMathOperand& Operand : InOperands)
	{
		FRigMapperMathInput& Entry = MathNode->Inputs.AddDefaulted_GetRef();
		Entry.NodeName = Operand.NodeName;
		Entry.ConstantValue = Operand.ConstantValue;
	}
	while (MathNode->GetInputPins().Num() < InOperands.Num())
	{
		MathNode->CreateInputPin();
	}
	while (MathNode->GetInputPins().Num() > FMath::Max(MinOperands, InOperands.Num()))
	{
		MathNode->RemoveInputPin(MathNode->GetInputPins().Last());
	}
	for (int32 Index = 0; Index < InOperands.Num() && Index < MathNode->GetInputPins().Num(); ++Index)
	{
		URigMapperDefinitionEditorGraphNode* Source = InOperands[Index].NodeName.IsEmpty()
			? nullptr
			: FindSourceNode(*Graph, InOperands[Index].NodeName, Error);
		ensureMsgf(Source || InOperands[Index].NodeName.IsEmpty(), TEXT("Preflighted MathOp source '%s' disappeared."),
			*InOperands[Index].NodeName);
		UE::RigMapper::GraphEdit::Private::LinkInputPin(*Schema, *MathNode, *MathNode->GetInputPins()[Index], Source);
	}
	MathNode->UpdateNodeFields();
	Notify(*Graph);
	return Ok(MathNode, TEXT("Updated MathOp."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::LayoutNodes(URigMapperDefinition* InDefinition)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FScopedTransaction Transaction(LOCTEXT("LayoutNodes", "Arrange RigMapper Nodes"));
	Graph->Modify();
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node)
		{
			Node->Modify();
		}
	}
	// Positions only: no MarkDefinitionOutOfSync or structure broadcast, which would invalidate
	// proposals and previews over a change the definition cannot see.
	Graph->LayoutNodes();
	Graph->NotifyGraphChanged();
	return Ok(nullptr, TEXT("Arranged the graph."));
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::AddComment(URigMapperDefinition* InDefinition, const FString& InText,
	const TArray<FString>& InEncloseNames, double InX, double InY)
{
	if (InEncloseNames.IsEmpty() && !UE::RigMapper::GraphEdit::Private::IsValidNodePosition(InX, InY))
	{
		return Fail(TEXT("Node positions must be finite and within +/-16777216."));
	}
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	TArray<UEdGraphNode*> Enclosed;
	for (const FString& Name : InEncloseNames)
	{
		FString Error;
		if (!UE::RigMapper::GraphEdit::Private::AddNodesToEnclose(*Graph, Name, Enclosed, Error))
		{
			return Fail(Error);
		}
	}
	// The schema helper opens its own transaction; this outer one keeps the text change in the same undo step.
	FScopedTransaction Transaction(LOCTEXT("AddComment", "Add RigMapper Comment"));
	const FVector2f Location(static_cast<float>(InX), static_cast<float>(InY));
	URigMapperCommentNode* Comment = URigMapperDefinitionEditorGraphSchema::CreateCommentNode(Graph, Location, Enclosed, false);
	check(Comment);
	if (!InText.IsEmpty())
	{
		Comment->Modify();
		Comment->OnRenameNode(InText);
	}
	Graph->NotifyGraphChanged();
	FResult Result = Ok(nullptr, Enclosed.IsEmpty() ? FString(TEXT("Added comment."))
		: UE::RigMapper::GraphEdit::Private::DescribeFittedComment(*Graph, *Comment, Enclosed, TEXT("Added comment.")));
	Result.NodeGuid = Comment->NodeGuid;
	Result.NodeName = Comment->NodeComment;
	return Result;
}

UEdGraphNode_Comment* FRigMapperGraphEditService::FindComment(URigMapperDefinitionEditorGraph& InGraph, const FGuid& InGuid,
	FString& OutError)
{
	for (UEdGraphNode* Node : InGraph.Nodes)
	{
		UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
		if (Comment && Comment->NodeGuid == InGuid)
		{
			return Comment;
		}
	}
	OutError = FString::Printf(TEXT("No comment with GUID %s. Use ListComments to find comment GUIDs."), *InGuid.ToString());
	return nullptr;
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::UpdateComment(URigMapperDefinition* InDefinition, const FGuid& InCommentGuid,
	const FRigMapperScriptCommentUpdate& InUpdate)
{
	using namespace UE::RigMapper::GraphEdit::Private;
	if (!InUpdate.bSetText && !InUpdate.bSetBounds && !InUpdate.bSetEnclosedNodes)
	{
		return Fail(TEXT("Nothing to update: set bSetText, bSetBounds or bSetEnclosedNodes."));
	}
	if (InUpdate.bSetBounds && InUpdate.bSetEnclosedNodes)
	{
		return Fail(TEXT("bSetBounds and bSetEnclosedNodes both size the comment; set only one."));
	}
	if (InUpdate.bSetBounds)
	{
		const bool bValidSize = FMath::IsFinite(InUpdate.Width) && FMath::IsFinite(InUpdate.Height)
			&& InUpdate.Width >= 1.0 && InUpdate.Height >= 1.0
			&& InUpdate.Width <= MaxNodeCoordinate && InUpdate.Height <= MaxNodeCoordinate;
		if (!IsValidNodePosition(InUpdate.X, InUpdate.Y) || !bValidSize)
		{
			return Fail(TEXT("Comment bounds must be finite and within +/-16777216, with a width and height of at least 1."));
		}
	}
	if (InUpdate.bSetEnclosedNodes && InUpdate.EncloseNames.IsEmpty())
	{
		return Fail(TEXT("EncloseNames is empty. To place the comment explicitly, use bSetBounds."));
	}
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareCommentWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	UEdGraphNode_Comment* Comment = FindComment(*Graph, InCommentGuid, Error);
	if (!Comment)
	{
		return Fail(Error);
	}
	TArray<UEdGraphNode*> Enclosed;
	if (InUpdate.bSetEnclosedNodes)
	{
		for (const FString& Name : InUpdate.EncloseNames)
		{
			if (!AddNodesToEnclose(*Graph, Name, Enclosed, Error))
			{
				return Fail(Error);
			}
		}
	}

	FScopedTransaction Transaction(LOCTEXT("UpdateComment", "Edit RigMapper Comment"));
	Comment->Modify();
	if (InUpdate.bSetBounds || InUpdate.bSetEnclosedNodes)
	{
		Graph->ForgetRebuildCommentMembers(Comment);
	}
	// Fitted first: renaming notifies the graph, whose panel then recreates the node widgets the fit measures.
	if (InUpdate.bSetBounds)
	{
		Comment->NodePosX = FMath::RoundToInt32(InUpdate.X);
		Comment->NodePosY = FMath::RoundToInt32(InUpdate.Y);
		Comment->NodeWidth = FMath::RoundToInt32(InUpdate.Width);
		Comment->NodeHeight = FMath::RoundToInt32(InUpdate.Height);
	}
	else if (InUpdate.bSetEnclosedNodes)
	{
		URigMapperDefinitionEditorGraphSchema::FitCommentAroundNodes(Comment, Enclosed);
	}
	if (InUpdate.bSetText)
	{
		Comment->OnRenameNode(InUpdate.Text);
	}
	// NotifyGraphChanged, not Notify: as with AddComment, the definition cannot see a comment, so this must
	// not mark the graph out of sync or invalidate proposals and previews.
	Graph->NotifyGraphChanged();
	FResult Result = Ok(nullptr, InUpdate.bSetEnclosedNodes
		? DescribeFittedComment(*Graph, *Comment, Enclosed, TEXT("Updated comment.")) : FString(TEXT("Updated comment.")));
	Result.NodeGuid = Comment->NodeGuid;
	Result.NodeName = Comment->NodeComment;
	return Result;
}

FRigMapperGraphEditService::FResult FRigMapperGraphEditService::RemoveComment(URigMapperDefinition* InDefinition, const FGuid& InCommentGuid)
{
	FResult Failure;
	URigMapperDefinitionEditorGraph* Graph = PrepareCommentWrite(InDefinition, Failure);
	if (!Graph)
	{
		return Failure;
	}
	FString Error;
	UEdGraphNode_Comment* Comment = FindComment(*Graph, InCommentGuid, Error);
	if (!Comment)
	{
		return Fail(Error);
	}
	// The graph panel drops a removed node's widget but not its selection, which the Details view would keep
	// showing; deselecting reports the change as the editor's own delete does.
	const TSharedPtr<SGraphEditor> GraphEditor = SGraphEditor::FindGraphEditorForGraph(Graph);
	if (GraphEditor && GraphEditor->GetSelectedNodes().Contains(Comment))
	{
		GraphEditor->SetNodeSelection(Comment, false);
	}
	FScopedTransaction Transaction(LOCTEXT("RemoveComment", "Remove RigMapper Comment"));
	Comment->Modify();
	// UEdGraph::RemoveNode, not the graph's RemoveNodes: that one broadcasts a structure change, which would
	// invalidate proposals and previews over a node the definition never sees.
	Graph->RemoveNode(Comment);
	FResult Result = Ok(nullptr, TEXT("Removed comment."));
	Result.NodeGuid = InCommentGuid;
	return Result;
}

#undef LOCTEXT_NAMESPACE
