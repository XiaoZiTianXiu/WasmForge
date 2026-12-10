// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperDefinitionEditorGraph.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorLog.h"
#include "RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperDefinitionEditorGraphSchema.h"
#include "RigMapperUtils.h"
#include "GraphEditor.h"
#include "SGraphNode.h"
#include "SGraphPanel.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "Algo/StableSort.h"
#include "Hash/CityHash.h"
#include "Misc/Crc.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigMapperDefinitionEditorGraph)

namespace UE::RigMapper::Graph::Private
{
	using FNodeKey = TPair<ERigMapperFeatureType, FString>;

	static TArray<FNodeKey> MakeNodeKeys(const TArray<UEdGraphNode*>& InNodes)
	{
		TArray<FNodeKey> Keys;
		for (const UEdGraphNode* Node : InNodes)
		{
			if (const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node))
			{
				Keys.Emplace(RigMapperNode->GetNodeType(), RigMapperNode->NodeName);
			}
		}
		return Keys;
	}

	static uint32 HashPropertyValue(const FProperty& InProperty, const void* InValue, uint32 InHash);

	/**
	 * The hashes below are saved as sync baselines and compared after a reload, so they use CRCs, which are fixed,
	 * rather than GetTypeHash and HashCombineFast, which may change between engine versions.
	 */
	static uint32 HashCount(const int32 InCount, const uint32 InHash)
	{
		return FCrc::MemCrc32(&InCount, sizeof(InCount), InHash);
	}

	static uint32 HashStructValue(const UStruct& InStruct, const void* InContainer, uint32 InHash)
	{
		for (TFieldIterator<FProperty> It(&InStruct); It; ++It)
		{
			for (int32 Index = 0; Index < It->ArrayDim; ++Index)
			{
				InHash = HashPropertyValue(**It, It->ContainerPtrToValuePtr<void>(InContainer, Index), InHash);
			}
		}
		return InHash;
	}

	/**
	 * Folds InValue into InHash. Exported text formats doubles with six fractional digits, which would hide smaller
	 * edits, so floating-point values are hashed by their bits and containers are walked to reach them.
	 */
	static uint32 HashPropertyValue(const FProperty& InProperty, const void* InValue, uint32 InHash)
	{
		if (const FNumericProperty* Numeric = CastField<FNumericProperty>(&InProperty); Numeric && Numeric->IsFloatingPoint())
		{
			return FCrc::MemCrc32(InValue, InProperty.GetElementSize(), InHash);
		}
		if (const FStructProperty* Struct = CastField<FStructProperty>(&InProperty))
		{
			return HashStructValue(*Struct->Struct, InValue, InHash);
		}
		if (const FArrayProperty* Array = CastField<FArrayProperty>(&InProperty))
		{
			FScriptArrayHelper Helper(Array, InValue);
			InHash = HashCount(Helper.Num(), InHash);
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				InHash = HashPropertyValue(*Array->Inner, Helper.GetRawPtr(Index), InHash);
			}
			return InHash;
		}
		if (const FMapProperty* Map = CastField<FMapProperty>(&InProperty))
		{
			// In iteration order, as exported text is.
			FScriptMapHelper Helper(Map, InValue);
			InHash = HashCount(Helper.Num(), InHash);
			for (FScriptMapHelper::FIterator It(Helper); It; ++It)
			{
				InHash = HashPropertyValue(*Map->KeyProp, Helper.GetKeyPtr(It), InHash);
				InHash = HashPropertyValue(*Map->ValueProp, Helper.GetValuePtr(It), InHash);
			}
			return InHash;
		}
		if (const FSetProperty* Set = CastField<FSetProperty>(&InProperty))
		{
			FScriptSetHelper Helper(Set, InValue);
			InHash = HashCount(Helper.Num(), InHash);
			for (FScriptSetHelper::FIterator It(Helper); It; ++It)
			{
				InHash = HashPropertyValue(*Set->ElementProp, Helper.GetElementPtr(It), InHash);
			}
			return InHash;
		}
		FString Text;
		InProperty.ExportText_Direct(Text, InValue, InValue, nullptr, PPF_None);
		return FCrc::StrCrc32(*Text, InHash);
	}

	/** Folds the values of InObject's editable properties, except InSkipFlags ones, into InHash. */
	static uint32 HashEditableProperties(const UObject& InObject, EPropertyFlags InSkipFlags, uint32 InHash)
	{
		for (TFieldIterator<FProperty> It(InObject.GetClass()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(InSkipFlags))
			{
				for (int32 Index = 0; Index < It->ArrayDim; ++Index)
				{
					InHash = HashPropertyValue(**It, It->ContainerPtrToValuePtr<void>(&InObject, Index), InHash);
				}
			}
		}
		return InHash;
	}

	static bool IsKeyOf(const FNodeKey& InKey, const UEdGraphNode* InNode)
	{
		const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(InNode);
		return RigMapperNode && InKey.Key == RigMapperNode->GetNodeType() && InKey.Value.Equals(RigMapperNode->NodeName, ESearchCase::CaseSensitive);
	}

	/**
	 * The feature the runtime evaluates for InName. FRigMapper::LoadDefinition keys features by name in this type
	 * order, so the last of several same-named features wins and the others are never reached. The graph shows
	 * that one: applying the graph then drops only features that never had an effect.
	 */
	static FRigMapperFeature* FindEvaluatedFeature(FRigMapperFeatureDefinitions& InFeatures, const FString& InName,
		ERigMapperFeatureType& OutFeatureType)
	{
		FRigMapperFeature* Found = nullptr;
		const auto FindLast = [&InName, &Found, &OutFeatureType](auto& InArray, ERigMapperFeatureType InType)
		{
			for (FRigMapperFeature& Feature : InArray)
			{
				// Case-insensitive, as the runtime's FName keys are.
				if (Feature.Name == InName)
				{
					Found = &Feature;
					OutFeatureType = InType;
				}
			}
		};
		FindLast(InFeatures.Multiply, ERigMapperFeatureType::Multiply);
		FindLast(InFeatures.WeightedSums, ERigMapperFeatureType::WeightedSum);
		FindLast(InFeatures.SDKs, ERigMapperFeatureType::SDK);
		FindLast(InFeatures.MathOps, ERigMapperFeatureType::MathOp);
		return Found;
	}

	/**
	 * Drops every feature another one shadows (see FindEvaluatedFeature), leaving what the graph can represent. A
	 * definition holding shadowed features then compares equal to the graph built from it.
	 */
	static void RemoveShadowedFeatures(FRigMapperFeatureDefinitions& InOutFeatures)
	{
		// FString keys hash and compare ignoring case, as the runtime's FName keys do. Visiting the arrays in
		// FindEvaluatedFeature's order leaves each name mapped to the feature that wins.
		TMap<FString, TPair<int32, int32>> Evaluated;
		int32 ArrayIndex = 0;
		const auto Record = [&Evaluated, &ArrayIndex](const auto& InArray)
		{
			for (int32 Index = 0; Index < InArray.Num(); ++Index)
			{
				Evaluated.Add(InArray[Index].Name, TPair<int32, int32>(ArrayIndex, Index));
			}
			++ArrayIndex;
		};
		Record(InOutFeatures.Multiply);
		Record(InOutFeatures.WeightedSums);
		Record(InOutFeatures.SDKs);
		Record(InOutFeatures.MathOps);

		ArrayIndex = 0;
		const auto Filter = [&Evaluated, &ArrayIndex](auto& InOutArray)
		{
			int32 Index = 0;
			InOutArray.RemoveAll([&Evaluated, &Index, ArrayIndex](const FRigMapperFeature& InFeature)
			{
				const TPair<int32, int32>* Winner = Evaluated.Find(InFeature.Name);
				const bool bShadowed = !Winner || Winner->Key != ArrayIndex || Winner->Value != Index;
				++Index;
				return bShadowed;
			});
			++ArrayIndex;
		};
		Filter(InOutFeatures.Multiply);
		Filter(InOutFeatures.WeightedSums);
		Filter(InOutFeatures.SDKs);
		Filter(InOutFeatures.MathOps);
	}

	static bool IsNameLess(const FString& Left, const FString& Right)
	{
		return Left.Compare(Right, ESearchCase::CaseSensitive) < 0;
	}

	static bool IsFeatureNameLess(const FRigMapperFeature& Left, const FRigMapperFeature& Right)
	{
		return IsNameLess(Left.Name, Right.Name);
	}

	static void SortDefinitionArrays(URigMapperDefinition& Definition)
	{
		// Graph traversal order is not definition array order for name-keyed features. Only normalize
		// disposable copies. Inputs stay in array order: the runtime assigns each input its array index,
		// so a different input order is a real difference. Operand and key order also stay unchanged.
		Definition.NullOutputs.Sort(IsNameLess);
		Definition.Features.Multiply.Sort(IsFeatureNameLess);
		Definition.Features.WeightedSums.Sort(IsFeatureNameLess);
		Definition.Features.SDKs.Sort(IsFeatureNameLess);
		Definition.Features.MathOps.Sort(IsFeatureNameLess);
	}

	/**
	 * Hash of the features in full. The content hash is their JSON form, which leaves out values such as a
	 * disabled bound; inputs and outputs are names only, which JSON holds completely. Features are taken in name
	 * order, as the graph compiles them in traversal order rather than the definition's array order.
	 */
	static uint32 HashFeatureState(const URigMapperDefinition& InDefinition)
	{
		FRigMapperFeatureDefinitions Features = InDefinition.Features;
		// Stable, so same-named features keep their relative order and the hash stays deterministic.
		Algo::StableSort(Features.Multiply, IsFeatureNameLess);
		Algo::StableSort(Features.WeightedSums, IsFeatureNameLess);
		Algo::StableSort(Features.SDKs, IsFeatureNameLess);
		Algo::StableSort(Features.MathOps, IsFeatureNameLess);
		// A map iterates in slot order, which depends on insertion history; the JSON form sorts these keys too.
		for (FRigMapperWsFeature& WeightedSum : Features.WeightedSums)
		{
			WeightedSum.Inputs.KeySort(IsNameLess);
		}
		return HashStructValue(*FRigMapperFeatureDefinitions::StaticStruct(), &Features, 0);
	}
}

static UClass* GetGraphNodeClassForFeatureType(ERigMapperFeatureType InNodeType)
{
	switch (InNodeType)
	{
	case ERigMapperFeatureType::Input:       return URigMapperDefinitionEditorGraphNode_Input::StaticClass();
	case ERigMapperFeatureType::WeightedSum: return URigMapperDefinitionEditorGraphNode_WeightedSum::StaticClass();
	case ERigMapperFeatureType::SDK:         return URigMapperDefinitionEditorGraphNode_SDK::StaticClass();
	case ERigMapperFeatureType::Multiply:    return URigMapperDefinitionEditorGraphNode_Multiply::StaticClass();
	case ERigMapperFeatureType::MathOp:		 return URigMapperDefinitionEditorGraphNode_MathOp::StaticClass();
	case ERigMapperFeatureType::Output:      return URigMapperDefinitionEditorGraphNode_Output::StaticClass();
	case ERigMapperFeatureType::NullOutput:  return URigMapperDefinitionEditorGraphNode_NullOutput::StaticClass();
	default:                                 return URigMapperDefinitionEditorGraphNode::StaticClass();
	}
}

URigMapperDefinitionEditorGraph::URigMapperDefinitionEditorGraph(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	Schema = URigMapperDefinitionEditorGraphSchema::StaticClass();
}

void URigMapperDefinitionEditorGraph::Initialize(URigMapperDefinition* InDefinition)
{
	WeakDefinition = InDefinition;
	// A graph saved before the state hash existed takes the definition it opens with as that baseline. Earlier changes
	// to values the content hash omits cannot be detected either way; later ones then are.
	if (InDefinition && SyncedDefinitionStateHash == 0 && SyncedDefinitionContentHash != 0
		&& InDefinition->ComputeContentHash() == SyncedDefinitionContentHash)
	{
		SyncedDefinitionStateHash = UE::RigMapper::Graph::Private::HashFeatureState(*InDefinition);
	}
}

void URigMapperDefinitionEditorGraph::PostEditUndo()
{
	Super::PostEditUndo();
	// The graph can receive its undo callback before UEdGraphNode::PostEditUndo, which normally resolves restored pin
	// links. Everything below, and the focus refresh the broadcast triggers, follows those links.
	UEdGraphPin::ResolveAllPinReferences();
	// These lookup maps are not serialized. Headless edits have no toolkit undo client to repair them.
	RebuildNodeMaps();
	RecomputeDefinitionOutOfSync();
	NotifyGraphChanged();
	OnGraphStructureUpdated.Broadcast();
}

bool URigMapperDefinitionEditorGraph::TryReconcileMatchingDefinition()
{
	// Reconciling would let a later rebuild discard pin state the comparison below cannot see. A clean graph's applied
	// state already dropped it, and reconciling keeps the graph, so a harmless external reorder does not rebuild it.
	if (!WeakDefinition.IsValid() || bIsRebuildingGraph || HoldsUnappliedDroppedPinState())
	{
		return false;
	}
	// The graph or definition can receive its undo callback before UEdGraphNode::PostEditUndo,
	// which normally resolves these references. Compilation must not read unresolved pin links.
	UEdGraphPin::ResolveAllPinReferences();
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>(
		(UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	ApplyToDefinition(Scratch);
	const uint32 DefinitionHash = WeakDefinition->ComputeContentHash();
	if (Scratch->ComputeContentHash() != DefinitionHash)
	{
		URigMapperDefinition* CanonicalDefinition = NewObject<URigMapperDefinition>(
			(UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		CanonicalDefinition->Inputs = WeakDefinition->Inputs;
		CanonicalDefinition->NullOutputs = WeakDefinition->NullOutputs;
		CanonicalDefinition->Outputs = WeakDefinition->Outputs;
		CanonicalDefinition->Features = WeakDefinition->Features;
		// The graph holds one node per name, so a definition with shadowed features never compiles back in full.
		UE::RigMapper::Graph::Private::RemoveShadowedFeatures(CanonicalDefinition->Features);
		UE::RigMapper::Graph::Private::SortDefinitionArrays(*Scratch);
		UE::RigMapper::Graph::Private::SortDefinitionArrays(*CanonicalDefinition);
		if (Scratch->ComputeContentHash() != CanonicalDefinition->ComputeContentHash())
		{
			return false;
		}
	}
	// The JSON form leaves out values such as a disabled bound; applying this graph would overwrite those.
	URigMapperDefinition* EvaluatedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	EvaluatedDefinition->Features = WeakDefinition->Features;
	UE::RigMapper::Graph::Private::RemoveShadowedFeatures(EvaluatedDefinition->Features);
	if (UE::RigMapper::Graph::Private::HashFeatureState(*Scratch) != UE::RigMapper::Graph::Private::HashFeatureState(*EvaluatedDefinition))
	{
		return false;
	}
	// A transaction can restore graph and definition together, but not this baseline. Keep the
	// restored nodes and links instead of rebuilding them and damaging a subsequent redo.
	RecordSyncBaseline(*WeakDefinition);
	MarkEpochsCurrent();
	SetDefinitionOutOfSync(false);
	return true;
}

bool URigMapperDefinitionEditorGraph::HasWeightedInputsCompilingDrops() const
{
	for (const UEdGraphNode* Node : Nodes)
	{
		const URigMapperDefinitionEditorGraphNode_WeightedSum* WeightedSum = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node);
		if (!WeightedSum)
		{
			continue;
		}
		TSet<FString> DriverNames;
		for (const FRigMapperWsInput& Input : WeightedSum->WeightedInputs)
		{
			bool bRepeated = false;
			DriverNames.Add(Input.Name, &bRepeated);
			if (Input.Name.IsEmpty() || bRepeated)
			{
				return true;
			}
		}
	}
	return false;
}

bool URigMapperDefinitionEditorGraph::HoldsUnappliedDroppedPinState() const
{
	// Not gated on the out-of-sync flag: undo restores pin state without writing that nontransactional flag. Compared
	// even when the graph holds no such state, as removing applied state is a change too: otherwise a reconcile would
	// record its absence, and undoing the removal would then read as unapplied.
	if (!bSyncedDroppedPinStateRecorded)
	{
		return HasWeightedInputsCompilingDrops();
	}
	return HashDroppedPinState() != SyncedDroppedPinStateHash;
}

uint32 URigMapperDefinitionEditorGraph::HashDroppedPinState() const
{
	// Case-sensitive, as a rename by case is still an edit. Nodes are taken in NodeGuid order, so node order does not
	// matter; chaining one CRC through them, rather than combining per-node CRCs with XOR, keeps identical edits to
	// two nodes from cancelling out, as CRC changes are linear.
	TArray<const URigMapperDefinitionEditorGraphNode_WeightedSum*> DroppingNodes;
	for (const UEdGraphNode* Node : Nodes)
	{
		const URigMapperDefinitionEditorGraphNode_WeightedSum* WeightedSum = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Node);
		if (!WeightedSum)
		{
			continue;
		}
		bool bCompilingDrops = false;
		TSet<FString> DriverNames;
		for (const FRigMapperWsInput& Input : WeightedSum->WeightedInputs)
		{
			bool bRepeated = false;
			DriverNames.Add(Input.Name, &bRepeated);
			bCompilingDrops |= Input.Name.IsEmpty() || bRepeated;
		}
		if (bCompilingDrops)
		{
			DroppingNodes.Add(WeightedSum);
		}
	}
	if (DroppingNodes.IsEmpty())
	{
		return 0;
	}
	DroppingNodes.Sort([](const URigMapperDefinitionEditorGraphNode_WeightedSum& Left, const URigMapperDefinitionEditorGraphNode_WeightedSum& Right)
	{
		return Left.NodeGuid < Right.NodeGuid;
	});
	// Saved as a baseline, so built from CRCs (see HashCount).
	uint32 Hash = 0;
	for (const URigMapperDefinitionEditorGraphNode_WeightedSum* WeightedSum : DroppingNodes)
	{
		Hash = FCrc::MemCrc32(&WeightedSum->NodeGuid, sizeof(FGuid), Hash);
		Hash = UE::RigMapper::Graph::Private::HashCount(WeightedSum->WeightedInputs.Num(), Hash);
		for (const FRigMapperWsInput& Input : WeightedSum->WeightedInputs)
		{
			Hash = UE::RigMapper::Graph::Private::HashCount(Input.Name.Len(), Hash);
			Hash = FCrc::StrCrc32(*Input.Name, Hash);
			Hash = FCrc::MemCrc32(&Input.Weight, sizeof(Input.Weight), Hash);
		}
	}
	// Zero means no such state, as the empty case returns.
	return Hash == 0 ? 1 : Hash;
}

void URigMapperDefinitionEditorGraph::ApplyToDefinition()
{
	ApplyToDefinition(WeakDefinition.Get());
}

void URigMapperDefinitionEditorGraph::ApplyToDefinition(URigMapperDefinition* InTargetDefinition)
{
	if (!InTargetDefinition)
	{
		return;
	}

	// Clear existing Definition data
	InTargetDefinition->Inputs.Empty();
	InTargetDefinition->Features.Multiply.Empty();
	InTargetDefinition->Features.WeightedSums.Empty();
	InTargetDefinition->Features.SDKs.Empty();
	InTargetDefinition->Features.MathOps.Empty();
	InTargetDefinition->Outputs.Empty();
	InTargetDefinition->NullOutputs.Empty();

	// Create definition features from graph nodes. Inputs compile in Nodes order, which ConstructNodes
	// seeds with the definition's input order (see there).
	for (UEdGraphNode* Node : Nodes)
	{
		if (URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node))
		{
			RigMapperNode->ApplyToDefinition(InTargetDefinition);
		}
	}

	// Keep the sync hash in step with what was just written, so reopening the asset editor does not
	// trigger a resync of a graph that already matches. Scratch compiles (preview) must not touch it.
	// Same for the out-of-sync flag: only a write to the asset definition clears it.
	if (InTargetDefinition == WeakDefinition.Get())
	{
		RecordSyncBaseline(*InTargetDefinition);
		MarkEpochsCurrent();
		SetDefinitionOutOfSync(false);
	}
}

void URigMapperDefinitionEditorGraph::NormalizeInputNodeOrder()
{
	// IsDefinitionOutOfSync, not the flag: a definition undo restored from before KeepGraph leaves the flag clear,
	// and reordering the kept graph to match it would let the sync reconcile away the content KeepGraph preserved.
	if (!WeakDefinition.IsValid() || IsDefinitionOutOfSync())
	{
		return;
	}
	const TArray<FString>& DefinitionInputs = WeakDefinition->Inputs;
	TArray<int32> InputSlots;
	TArray<URigMapperDefinitionEditorGraphNode*> InputNodesInGraphOrder;
	for (int32 NodeIndex = 0; NodeIndex < Nodes.Num(); ++NodeIndex)
	{
		URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Nodes[NodeIndex]);
		if (RigMapperNode && RigMapperNode->GetNodeType() == ERigMapperFeatureType::Input)
		{
			InputSlots.Add(NodeIndex);
			InputNodesInGraphOrder.Add(RigMapperNode);
		}
	}
	const auto GetDefinitionIndex = [&DefinitionInputs](const URigMapperDefinitionEditorGraphNode& Node)
	{
		const int32 Index = DefinitionInputs.IndexOfByPredicate([&Node](const FString& Name)
		{
			return Name.Equals(Node.NodeName, ESearchCase::CaseSensitive);
		});
		return Index == INDEX_NONE ? MAX_int32 : Index;
	};
	TArray<URigMapperDefinitionEditorGraphNode*> InputNodesInDefinitionOrder = InputNodesInGraphOrder;
	Algo::StableSort(InputNodesInDefinitionOrder,
		[&GetDefinitionIndex](const URigMapperDefinitionEditorGraphNode* Left, const URigMapperDefinitionEditorGraphNode* Right)
		{
			return GetDefinitionIndex(*Left) < GetDefinitionIndex(*Right);
		});
	if (InputNodesInDefinitionOrder == InputNodesInGraphOrder)
	{
		return;
	}
	// Order-only fix-up of an in-sync graph: the compiled content now matches the definition it was
	// synced to, so the package is not dirtied and the change is not transacted.
	for (int32 Index = 0; Index < InputSlots.Num(); ++Index)
	{
		Nodes[InputSlots[Index]] = InputNodesInDefinitionOrder[Index];
	}
}

void URigMapperDefinitionEditorGraph::RebuildGraph()
{
	// Construction links pins through the same code paths as user edits; without the guard they would
	// mark the rebuilt graph as holding unapplied changes when it exactly matches the definition.
	// Comments survive the rebuild but the nodes they enclose are recreated elsewhere, so remember each
	// comment's contents by type and name, then lay the recreated nodes out at once and fit each comment around
	// its own. Placing them here, not on a later tick, means no caller ever sees them stacked at default
	// positions, where a box would cover nodes it never held.
	using namespace UE::RigMapper::Graph::Private;
	TArray<TPair<TWeakObjectPtr<UEdGraphNode_Comment>, TArray<FNodeKey>>> CommentKeys;
	// With the previous rebuild's members, which a second rebuild before the deferred layout would otherwise lose.
	for (const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& Content : CollectCommentContentsWithRebuildMembers())
	{
		CommentKeys.Emplace(Content.Key, MakeNodeKeys(Content.Value));
	}

	bIsRebuildingGraph = true;
	RemoveDefinitionNodes();
	ConstructNodes();
	bIsRebuildingGraph = false;

	TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> RecreatedContents;
	for (const TPair<TWeakObjectPtr<UEdGraphNode_Comment>, TArray<FNodeKey>>& Keys : CommentKeys)
	{
		UEdGraphNode_Comment* Comment = Keys.Key.Get();
		if (!Comment)
		{
			continue;
		}
		TArray<UEdGraphNode*> Recreated = Nodes.FilterByPredicate([&Keys](const UEdGraphNode* Node)
		{
			return Keys.Value.ContainsByPredicate([Node](const FNodeKey& Key)
			{
				return IsKeyOf(Key, Node);
			});
		});
		// A comment whose nodes are all gone keeps its place, as it does when they are deleted in the graph.
		if (!Recreated.IsEmpty())
		{
			RecreatedContents.Emplace(Comment, MoveTemp(Recreated));
		}
	}
	LayoutNodes(RecreatedContents);
	RebuildCommentMembers.Reset();
	for (const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& Content : RecreatedContents)
	{
		FRebuildCommentMembers& Fitted = RebuildCommentMembers.AddDefaulted_GetRef();
		Fitted.Comment = { Content.Key, FIntPoint(Content.Key->NodePosX, Content.Key->NodePosY) };
		Fitted.Size = FIntPoint(Content.Key->NodeWidth, Content.Key->NodeHeight);
		for (UEdGraphNode* Node : Content.Value)
		{
			Fitted.Members.Add({ Node, FIntPoint(Node->NodePosX, Node->NodePosY) });
		}
	}
	// Written without Modify(): a transaction must not restore the advanced epoch along with old nodes. The rebuild
	// replaced the graph outside undo, so undoing a transaction that recorded the graph earlier restores nodes from
	// before it; their older epoch reports them as a conflict rather than edits a save would apply.
	++ResolutionEpoch;
	MarkEpochsCurrent();
	SetDefinitionOutOfSync(false);
	if (WeakDefinition.IsValid())
	{
		RecordSyncBaseline(*WeakDefinition);
	}
	NotifyGraphChanged();
	RequestRefreshLayout(true);
	OnGraphStructureUpdated.Broadcast();
}

void URigMapperDefinitionEditorGraph::RebuildGraphKeepingDefinition()
{
	// RebuildGraph advances ResolutionEpoch, which is what reports undone edits from before this as a conflict.
	RebuildGraph();
}

void URigMapperDefinitionEditorGraph::ApplyToDefinitionKeepingGraph()
{
	if (URigMapperDefinition* Definition = WeakDefinition.Get())
	{
		// Written without Modify(), as ResolutionEpoch is: a transaction must not undo the advance itself. Undo can
		// still move the definition's value back, so new values come from one session-wide counter: a value
		// reached again after undo would make a snapshot from before the earlier KeepGraph look current.
		static int32 LastKeepEpoch = 0;
		Definition->EditorGraphKeepEpoch = ++LastKeepEpoch;
		ApplyToDefinition(Definition);
	}
}

void URigMapperDefinitionEditorGraph::MarkEpochsCurrent()
{
	GraphResolutionEpoch = ResolutionEpoch;
	if (const URigMapperDefinition* Definition = WeakDefinition.Get())
	{
		DefinitionKeepEpoch = Definition->EditorGraphKeepEpoch;
	}
}

void URigMapperDefinitionEditorGraph::RecordSyncBaseline(const URigMapperDefinition& InDefinition)
{
	SyncedDefinitionContentHash = InDefinition.ComputeContentHash();
	SyncedDefinitionStateHash = UE::RigMapper::Graph::Private::HashFeatureState(InDefinition);
	SyncedDroppedPinStateHash = HashDroppedPinState();
	bSyncedDroppedPinStateRecorded = true;
}

bool URigMapperDefinitionEditorGraph::IsAtSyncBaseline(const URigMapperDefinition& InDefinition) const
{
	// A zero state hash comes from a graph saved before it was recorded; the content hash alone is its baseline.
	return InDefinition.ComputeContentHash() == SyncedDefinitionContentHash
		&& (SyncedDefinitionStateHash == 0 || UE::RigMapper::Graph::Private::HashFeatureState(InDefinition) == SyncedDefinitionStateHash);
}

bool URigMapperDefinitionEditorGraph::IsDefinitionRestoredFromBeforeKeepGraph() const
{
	// Restored content equal to what the graph was synced with discards nothing, so it is not a conflict.
	const URigMapperDefinition* Definition = WeakDefinition.Get();
	return Definition && Definition->EditorGraphKeepEpoch != DefinitionKeepEpoch && !IsAtSyncBaseline(*Definition);
}

void URigMapperDefinitionEditorGraph::ClearStaleRestoredDefinitionConflict()
{
	// Only for a flag set by RecordRestoredDefinitionConflict, and only at the baseline: reconciling compiles the
	// graph, too costly to repeat on every sync of unapplied edits.
	const URigMapperDefinition* Definition = WeakDefinition.Get();
	if (bOutOfSyncFromRestoredDefinition && Definition && IsAtSyncBaseline(*Definition))
	{
		TryReconcileMatchingDefinition();
	}
}

void URigMapperDefinitionEditorGraph::RecordRestoredDefinitionConflict()
{
	// The epochs are transient, but the flag and the sync baseline are saved, so after a reload
	// HasSyncConflictWithDefinition still reports the definition differing from the baseline. Not transacted, like
	// every other write of the flag.
	if (IsDefinitionRestoredFromBeforeKeepGraph() && !bDefinitionOutOfSync)
	{
		SetDefinitionOutOfSync(true);
		bOutOfSyncFromRestoredDefinition = true;
	}
}

void URigMapperDefinitionEditorGraph::MarkDefinitionOutOfSync()
{
	if (bIsRebuildingGraph || bDefinitionOutOfSync)
	{
		return;
	}
	SetDefinitionOutOfSync(true);
}

void URigMapperDefinitionEditorGraph::RecomputeDefinitionOutOfSync()
{
	if (bIsRebuildingGraph || !WeakDefinition.IsValid())
	{
		return;
	}

	if (TryReconcileMatchingDefinition())
	{
		return;
	}

	// A graph-only undo after save no longer matches the applied definition. The sync baseline
	// stays outside transactions so restoring the old dirty flag cannot hide those unapplied edits.
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>(
		(UObject*)GetTransientPackage(),
		URigMapperDefinition::StaticClass(),
		NAME_None,
		RF_Transient);
	ApplyToDefinition(Scratch);
	// A matching compile says nothing about pin state compiling drops.
	SetDefinitionOutOfSync(HoldsUnappliedDroppedPinState() || !IsAtSyncBaseline(*Scratch));
}

void URigMapperDefinitionEditorGraph::SetDefinitionOutOfSync(bool bOutOfSync)
{
	if (bIsRebuildingGraph || bDefinitionOutOfSync == bOutOfSync)
	{
		return;
	}
	bDefinitionOutOfSync = bOutOfSync;
	bOutOfSyncFromRestoredDefinition = false;
	OnDefinitionDirtyStateChanged.Broadcast();
}

bool URigMapperDefinitionEditorGraph::HasSyncConflictWithDefinition() const
{
	if (IsDefinitionRestoredFromBeforeKeepGraph())
	{
		return true;
	}
	if (!WeakDefinition.IsValid() || !bDefinitionOutOfSync)
	{
		return false;
	}
	// D != S while the graph holds unapplied work: an external mutation happened after the artist
	// started editing. Inspection is allowed to report this without compiling or mutating state.
	// An older graph epoch means undo restored edits that RebuildGraphKeepingDefinition discarded.
	return GraphResolutionEpoch != ResolutionEpoch || !IsAtSyncBaseline(*WeakDefinition);
}

int64 URigMapperDefinitionEditorGraph::ComputeSyncConflictStamp()
{
	if (!HasSyncConflictWithDefinition())
	{
		return INDEX_NONE;
	}
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>(
		(UObject*)GetTransientPackage(),
		URigMapperDefinition::StaticClass(),
		NAME_None,
		RF_Transient);
	ApplyToDefinition(Scratch);
	// Compiling drops graph state such as the weight of an input with no name or which pin a link uses, and
	// KeepDefinition discards that too, so the stamp also covers every node's editable properties and links,
	// compared case-sensitively.
	using namespace UE::RigMapper::Graph::Private;
	uint32 NodeStateHash = 0;
	for (const UEdGraphNode* Node : Nodes)
	{
		if (const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
		{
			// Comments survive KeepDefinition, but it refits each one around its recreated nodes, discarding a
			// move or resize.
			const int32 Bounds[] = { Comment->NodePosX, Comment->NodePosY, Comment->NodeWidth, Comment->NodeHeight };
			NodeStateHash = FCrc::MemCrc32(Bounds, sizeof(Bounds), NodeStateHash);
			continue;
		}
		const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
		if (!RigMapperNode)
		{
			continue;
		}
		NodeStateHash = FCrc::StrCrc32(*RigMapperNode->GetClass()->GetName(), NodeStateHash);
		// KeepDefinition recreates the node, so a move is discarded too.
		const int32 Position[] = { RigMapperNode->NodePosX, RigMapperNode->NodePosY };
		NodeStateHash = FCrc::MemCrc32(Position, sizeof(Position), NodeStateHash);
		NodeStateHash = HashEditableProperties(*RigMapperNode, CPF_None, NodeStateHash);
		// The comment bubble is not an editable property, and KeepDefinition recreates the node without it.
		NodeStateHash = FCrc::StrCrc32(*RigMapperNode->NodeComment, NodeStateHash);
		const uint8 BubbleState[] = { RigMapperNode->bCommentBubbleVisible, RigMapperNode->bCommentBubblePinned };
		NodeStateHash = FCrc::MemCrc32(BubbleState, sizeof(BubbleState), NodeStateHash);
		for (const UEdGraphPin* Pin : RigMapperNode->Pins)
		{
			// Pasted pin data that fails to import leaves a null entry.
			if (!Pin)
			{
				continue;
			}
			NodeStateHash = FCrc::StrCrc32(*Pin->PinName.ToString(), NodeStateHash);
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				const URigMapperDefinitionEditorGraphNode* LinkedNode = Linked ? Cast<URigMapperDefinitionEditorGraphNode>(Linked->GetOwningNode()) : nullptr;
				if (LinkedNode)
				{
					const uint8 LinkedType = static_cast<uint8>(LinkedNode->GetNodeType());
					NodeStateHash = FCrc::MemCrc32(&LinkedType, sizeof(LinkedType), NodeStateHash);
					NodeStateHash = FCrc::StrCrc32(*LinkedNode->NodeName, NodeStateHash);
					NodeStateHash = FCrc::StrCrc32(*Linked->PinName.ToString(), NodeStateHash);
				}
			}
		}
	}
	// The content hash is the JSON form, which leaves out values JSON cannot hold, such as a disabled bound;
	// the editable properties cover those. EditConst skips bValidated, which validating changes on its own.
	const uint32 DefinitionStateHash = HashEditableProperties(*WeakDefinition, CPF_EditConst, 0);
	const uint32 Hashes[] = { WeakDefinition->ComputeContentHash(), Scratch->ComputeContentHash(), NodeStateHash, DefinitionStateHash };
	// AI tools carry the stamp as a JSON number, a double, which holds integers exactly only up to 2^53.
	constexpr uint64 JsonExactIntegerMask = (uint64(1) << 53) - 1;
	return static_cast<int64>(CityHash64(reinterpret_cast<const char*>(Hashes), sizeof(Hashes)) & JsonExactIntegerMask);
}

void URigMapperDefinitionEditorGraph::SyncGraphFromDefinition()
{
	if (!WeakDefinition.IsValid())
	{
		return;
	}

	// Definition notifications can arrive before this graph's PostEditUndo. A stale baseline does
	// not require a rebuild when the transaction restored both representations to matching content.
	if (IsAtSyncBaseline(*WeakDefinition))
	{
		// Undo can restore an older definition epoch with the same content; adopt it so a later external edit is
		// not mistaken for content from before a KeepGraph. The graph's own epoch is left to report its conflict.
		DefinitionKeepEpoch = WeakDefinition->EditorGraphKeepEpoch;
		ClearStaleRestoredDefinitionConflict();
		return;
	}
	if (TryReconcileMatchingDefinition())
	{
		return;
	}
	if (IsDefinitionRestoredFromBeforeKeepGraph())
	{
		UE_LOGF(LogRigMapperEditor, Warning,
			"Undo restored RigMapper definition %ls to content from before its graph was kept; keeping the graph. Resolve the conflict before saving.",
			*WeakDefinition->GetPathName());
		// IsDefinitionOutOfSync now holds without its flag changing, so report it for the unapplied indicator.
		OnDefinitionDirtyStateChanged.Broadcast();
		return;
	}
	if (bDefinitionOutOfSync)
	{
		UE_LOGF(LogRigMapperEditor, Warning,
			"RigMapper definition %ls changed outside the graph while the graph has unapplied edits; keeping the graph. Apply or discard the graph before accepting the external change.",
			*WeakDefinition->GetPathName());
		return;
	}
	RebuildGraph();
}

void URigMapperDefinitionEditorGraph::ConstructNodes()
{
	if (!WeakDefinition.IsValid())
	{
		return;
	}
	URigMapperDefinition* Definition = WeakDefinition.Get();

	// The runtime indexes inputs by array position, and ApplyToDefinition emits them in Nodes order.
	// Creating them first, in definition order, ties each index to its node rather than its name, so
	// renaming an input keeps its index; new inputs are appended, and undo restores the Nodes order.
	for (const FString& Input : Definition->Inputs)
	{
		if (!InputNodes.Contains(Input))
		{
			ConstructGraphNode(Input, ERigMapperFeatureType::Input);
		}
	}

	for (const TPair<FString, FString>& Output : Definition->Outputs)
	{
		ConstructGraphNodesRec(Definition, Output.Key, true);
	}

	// Generate nodes not related to any output
	TArray<FString> FeatureNames;
	Definition->Features.GetFeatureNames(FeatureNames);
	for (const FString& Feature : FeatureNames)
	{
		if (!WSNodes.Contains(Feature) 
			&& !SDKNodes.Contains(Feature) 
			&& !MathNodes.Contains(Feature) 
			&& !MultiplyNodes.Contains(Feature))
		{
			ConstructGraphNodesRec(Definition, Feature, false);
		}
	}
	for (const FString& NullOutput : Definition->NullOutputs)
	{
		if (!NullOutputNodes.Contains(NullOutput))
		{
			ConstructGraphNode(NullOutput, ERigMapperFeatureType::NullOutput);
		}
	}
}

TArray<URigMapperDefinitionEditorGraphNode*> URigMapperDefinitionEditorGraph::GetNodesByName(const TArray<FString>& Inputs, const TArray<FString>& Features, const TArray<FString>& Outputs, const TArray<FString>& NullOutputs) const
{
	TArray<URigMapperDefinitionEditorGraphNode*> OutNodes;
	OutNodes.Reserve(Inputs.Num() + Features.Num() + Outputs.Num() + NullOutputs.Num());

	auto AddNodesByNameFromMap = [&OutNodes](const TArray<FString>& InArray, TMap<FString, URigMapperDefinitionEditorGraphNode*> InMap)
	{
		for (const FString& NodeName : InArray)
		{
			if (URigMapperDefinitionEditorGraphNode** Node = InMap.Find(NodeName))
			{
				OutNodes.Add(*Node);
			}
		}
	};

	AddNodesByNameFromMap(Inputs, InputNodes);
	AddNodesByNameFromMap(Features, SDKNodes);
	AddNodesByNameFromMap(Features, WSNodes);
	AddNodesByNameFromMap(Features, MultiplyNodes);
	AddNodesByNameFromMap(Features, MathNodes);
	AddNodesByNameFromMap(Outputs, OutputNodes);
	AddNodesByNameFromMap(NullOutputs, NullOutputNodes);

	return OutNodes;
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::FindFeatureNodeByName(const FString& InNodeName)
{
	if (URigMapperDefinitionEditorGraphNode* FoundNode = WSNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	if (URigMapperDefinitionEditorGraphNode* FoundNode = SDKNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	if (URigMapperDefinitionEditorGraphNode* FoundNode = MultiplyNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	if (URigMapperDefinitionEditorGraphNode* FoundNode = MathNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	if (URigMapperDefinitionEditorGraphNode* FoundNode = InputNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	return nullptr;
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::FindOutputNodeByName(const FString& InNodeName)
{
	if (URigMapperDefinitionEditorGraphNode* FoundNode = OutputNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	if (URigMapperDefinitionEditorGraphNode* FoundNode = NullOutputNodes.FindRef(InNodeName))
	{
		return FoundNode;
	}
	return nullptr;
}

TArray<FString> URigMapperDefinitionEditorGraph::GetNodesByType(ERigMapperFeatureType InNodeType) const
{
	TArray<FString> OutNodeNames;
	switch (InNodeType)
	{
	case ERigMapperFeatureType::Input:
		InputNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::WeightedSum:
		WSNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::SDK:
		SDKNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::Multiply:
		MultiplyNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::MathOp:
		MathNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::Output:
		OutputNodes.GenerateKeyArray(OutNodeNames);
		break;
	case ERigMapperFeatureType::NullOutput:
		NullOutputNodes.GenerateKeyArray(OutNodeNames);
		break;
	default:
		break;
	}
	return OutNodeNames;
}

bool URigMapperDefinitionEditorGraph::UpdateNodeNameInMap(const FString& InOldName, const FString& InNewName, const ERigMapperFeatureType InNodeType)
{
	TMap<FString, URigMapperDefinitionEditorGraphNode*>* NodeMap = nullptr;
	switch (InNodeType)
	{
	case ERigMapperFeatureType::WeightedSum: NodeMap = &WSNodes; break;
	case ERigMapperFeatureType::SDK: NodeMap = &SDKNodes; break;
	case ERigMapperFeatureType::Multiply: NodeMap = &MultiplyNodes; break;
	case ERigMapperFeatureType::MathOp: NodeMap = &MathNodes; break;
	case ERigMapperFeatureType::Input: NodeMap = &InputNodes; break;
	case ERigMapperFeatureType::Output: NodeMap = &OutputNodes; break;
	case ERigMapperFeatureType::NullOutput: NodeMap = &NullOutputNodes; break;
	default: break;
	}
	if (!NodeMap)
	{
		return false;
	}
	URigMapperDefinitionEditorGraphNode* FoundNode = NodeMap->FindRef(InOldName);
	if (!FoundNode)
	{
		return false;
	}
	// Remove before Add: FString keys compare case-insensitively, so on a case-only rename
	// ("Jaw" -> "jaw") Add would overwrite the entry and Remove would then delete it.
	NodeMap->Remove(InOldName);
	NodeMap->Add(InNewName, FoundNode);
	return true;
}

bool URigMapperDefinitionEditorGraph::RemoveNodeFromMap(const FString& InNodeName, const ERigMapperFeatureType InNodeType)
{
	switch (InNodeType)
	{
	case ERigMapperFeatureType::WeightedSum:
		WSNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::SDK:
		SDKNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::Multiply:
		MultiplyNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::MathOp:
		MathNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::Input:
		InputNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::Output:
		OutputNodes.Remove(InNodeName);
		break;
	case ERigMapperFeatureType::NullOutput:
		NullOutputNodes.Remove(InNodeName);
		break;
	default:
		return false;
	}
	return true;
}

void URigMapperDefinitionEditorGraph::RebuildNodeMaps()
{
	InputNodes.Reset();
	SDKNodes.Reset();
	WSNodes.Reset();
	MultiplyNodes.Reset();
	MathNodes.Reset();
	OutputNodes.Reset();
	NullOutputNodes.Reset();
	for (UEdGraphNode* Node : Nodes)
	{
		if (URigMapperDefinitionEditorGraphNode* RMNode =
			Cast<URigMapperDefinitionEditorGraphNode>(Node))
		{
			AddNodeToMap(RMNode->GetNodeType(), RMNode->NodeName, RMNode);
		}
	}
}

FVector2D URigMapperDefinitionEditorGraph::GetNextNodeSlotPosition(ERigMapperFeatureType InNodeType) const
{
	constexpr double NodeSpacingY = 25.0;
	constexpr double InputMarginX = 50.0;
	constexpr double OutputMarginX = 50.0;
	constexpr double DefaultOutputOffsetX = 400.0;

	const bool bIsOutput = InNodeType != ERigMapperFeatureType::Input; // Treat all node types except input as output
	
	const TMap<FString, URigMapperDefinitionEditorGraphNode*>& RelevantNodes = bIsOutput ? OutputNodes : InputNodes;
	
	double MaxBottomY = 0.0;
	bool bFoundAny = false;
	
	auto AccumulateMaxY = [&MaxBottomY, &bFoundAny](const TMap<FString, URigMapperDefinitionEditorGraphNode*>& NodeMap)
	{
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : NodeMap)
		{
			const double BottomY = Pair.Value->NodePosY
				+ Pair.Value->GetDimensions().Y
				+ Pair.Value->GetMargin().Y;
			MaxBottomY = FMath::Max(MaxBottomY, BottomY);
			bFoundAny = true;
		}
	};

	AccumulateMaxY(RelevantNodes);
	if (bIsOutput)
	{
		AccumulateMaxY(NullOutputNodes);
	}

	const double PosY = bFoundAny ? MaxBottomY + NodeSpacingY : 0.0;
	double PosX = 0.0;
	if (bIsOutput)
	{
		if (!OutputNodes.IsEmpty())
		{
			PosX = OutputNodes.CreateConstIterator().Value()->NodePosX;
		}
		else if (!NullOutputNodes.IsEmpty())
		{
			PosX = NullOutputNodes.CreateConstIterator().Value()->NodePosX;
		}
		else
		{
			// Because there are no output nodes, derrive position from the righmost input node
			double MaxInputRight = 0.0;
			for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : InputNodes)
			{
				const double RightEdge = Pair.Value->NodePosX + Pair.Value->GetDimensions().X + InputMarginX;
				MaxInputRight = FMath::Max(MaxInputRight, RightEdge);
			}
			PosX = MaxInputRight > 0.0 ? MaxInputRight + OutputMarginX : DefaultOutputOffsetX;
		}
	}
	return FVector2D(PosX, PosY);
}

FVector2D URigMapperDefinitionEditorGraph::GetNextNodeSlotPositionFromNode(const URigMapperDefinitionEditorGraphNode* InNode) const
{
	constexpr double NodeSpacingY = 25.0;
	double PosX = 0.0;
	double PosY = 0.0;
	if (InNode)
	{
		PosX = InNode->GetNodePosX();
		PosY = InNode->GetDimensions().Y + InNode->GetNodePosY() + NodeSpacingY;
	}
	return FVector2D(PosX, PosY);
}

void URigMapperDefinitionEditorGraph::AddNodeToMap(const ERigMapperFeatureType NodeType, const FString& NodeName, URigMapperDefinitionEditorGraphNode* Node)
{
	switch (NodeType)
	{
	case ERigMapperFeatureType::WeightedSum:
		WSNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::SDK:
		SDKNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::Multiply:
		MultiplyNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::MathOp:
		MathNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::Input:
		InputNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::Output:
		OutputNodes.Add(NodeName, Node);
		break;
	case ERigMapperFeatureType::NullOutput:
		NullOutputNodes.Add(NodeName, Node);
		break;
	default:
		break;
	}
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::ConstructGraphNodesRec(URigMapperDefinition* Definition, const FString& NodeName, bool bIsOutputNode)
{
	// No need to do anything is node was already created. Output nodes should not be referenced by other nodes and should only get created once.
	if (!bIsOutputNode)
	{
		URigMapperDefinitionEditorGraphNode** ExistingNode = InputNodes.Find(NodeName);
		if (!ExistingNode)
		{
			ExistingNode = WSNodes.Find(NodeName);
		}
		if (!ExistingNode)
		{
			ExistingNode = SDKNodes.Find(NodeName);
		}
		if (!ExistingNode)
		{
			ExistingNode = MathNodes.Find(NodeName);
		}
		if (!ExistingNode)
		{
			ExistingNode = MultiplyNodes.Find(NodeName);
		}
		if (ExistingNode)
		{
			return *ExistingNode;
		}
	}

	// Node was not created (referenced by a previously created node)
	if (bIsOutputNode)
	{
		return ConstructOutputNode(Definition, NodeName);
	}
	if (Definition->Inputs.Contains(NodeName))
	{
		return ConstructGraphNode(NodeName, ERigMapperFeatureType::Input);
	}
	return ConstructFeatureNode(Definition, NodeName);
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::ConstructOutputNode(URigMapperDefinition* Definition, const FString& NodeName)
{
	if (const FString* LinkedInputName = Definition->Outputs.Find(NodeName))
	{
		URigMapperDefinitionEditorGraphNode* Node = ConstructGraphNode(NodeName, ERigMapperFeatureType::Output);
		
		if (URigMapperDefinitionEditorGraphNode* LinkedNode = ConstructGraphNodesRec(Definition, *LinkedInputName, false))
		{
			LinkGraphNodes(LinkedNode, Node);
		}
		else
		{
			// Output node is saved without connection.
			UEdGraphPin* InPin = Node->CreateInputPin();
			InPin->bHidden = false;
		}

		return Node;
	}
	return nullptr;
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::ConstructFeatureNode(URigMapperDefinition* Definition, const FString& NodeName)
{
	ERigMapperFeatureType FeatureType;

	if (const FRigMapperFeature* Feature = UE::RigMapper::Graph::Private::FindEvaluatedFeature(Definition->Features, NodeName, FeatureType))
	{
		if (URigMapperDefinitionEditorGraphNode* Node = ConstructGraphNode(NodeName, FeatureType))
		{
			Node->LoadFromFeature(Feature);
			TArray<FString> FeatureInputNames;
			Feature->GetInputs(FeatureInputNames);

			for (const FString& FeatureInput : FeatureInputNames)
			{
				URigMapperDefinitionEditorGraphNode* LinkedNode = nullptr;
				if (!FeatureInput.IsEmpty())
				{
					LinkedNode = ConstructGraphNodesRec(Definition, FeatureInput, false);
				}
				if (LinkedNode)
				{
					LinkGraphNodes(LinkedNode, Node);
				}
				else
				{
					// Feature node is saved without connected input pin.
					UEdGraphPin* InPin = Node->CreateInputPin();
					InPin->bHidden = false;
				}
			}

			if (FeatureInputNames.Num() == 0)
			{
				Node->CreateInputPin();
			}
			if (FeatureInputNames.Num() <= 1 && FeatureType == ERigMapperFeatureType::Multiply)
			{
				Node->CreateInputPin();
			}

			Node->UpdateNodeFields();
			return Node;
		}
	}
	return nullptr;
}

void URigMapperDefinitionEditorGraph::LinkGraphNodes(URigMapperDefinitionEditorGraphNode* InNode, URigMapperDefinitionEditorGraphNode* OutNode)
{
	if (InNode != OutNode)
	{
		UEdGraphPin* InPin = OutNode->CreateInputPin();
		InPin->bHidden = false;

		UEdGraphPin* OutPin = InNode->GetOutputPin();
		if (!OutPin)
		{
			OutPin = InNode->CreateOutputPin();
			OutPin->bHidden = false;
		}
		if (OutPin)
		{
			OutPin->MakeLinkTo(InPin);
		}
	}
}
		

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::ConstructGraphNode(const FString& NodeName, const ERigMapperFeatureType NodeType)
{
	if (!WeakDefinition.IsValid())
	{
		return nullptr;
	}
	
	constexpr bool bSelectNewNode = false;
	
	URigMapperDefinitionEditorGraphNode* Node = NewObject<URigMapperDefinitionEditorGraphNode>(
		this, GetGraphNodeClassForFeatureType(NodeType), NAME_None, RF_Transactional);
	this->AddNode(Node, /*bUserAction=*/ false, /*bSelectNewNode=*/ bSelectNewNode);
	Node->CreateNewGuid();
	Node->PostPlacedNewNode();

	Node->SetupNode(NodeName, NodeType);
	if (NodeType != ERigMapperFeatureType::NullOutput && NodeType != ERigMapperFeatureType::Output)
	{
		// One output node must be created for non output types, even if node is "hanging".
		UEdGraphPin* OutPin = Node->GetOutputPin();
		if (!OutPin)
		{
			OutPin = Node->CreateOutputPin();
			OutPin->bHidden = false;
		}
	}
	AddNodeToMap(NodeType, NodeName, Node);
	
	return Node;
}


void URigMapperDefinitionEditorGraph::GetExistingNodeNames(const ERigMapperFeatureType InNodeType, TArray<FString>& OutExistingNames)
{
	OutExistingNames.Reset();
	if (InNodeType == ERigMapperFeatureType::Output || InNodeType == ERigMapperFeatureType::NullOutput)
	{
		OutExistingNames.Reserve(OutputNodes.Num() + NullOutputNodes.Num());
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : OutputNodes) { OutExistingNames.Add(Pair.Key); }
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : NullOutputNodes) { OutExistingNames.Add(Pair.Key); }
	}
	else
	{
		OutExistingNames.Reserve(InputNodes.Num() + WSNodes.Num() + SDKNodes.Num() + MultiplyNodes.Num() + MathNodes.Num());
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : InputNodes) { OutExistingNames.Add(Pair.Key); }
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : WSNodes) { OutExistingNames.Add(Pair.Key); }
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : SDKNodes) { OutExistingNames.Add(Pair.Key); }
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : MathNodes) { OutExistingNames.Add(Pair.Key); }
		for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Pair : MultiplyNodes) { OutExistingNames.Add(Pair.Key); }
	}
}

URigMapperDefinitionEditorGraphNode* URigMapperDefinitionEditorGraph::CreateGraphNode(const ERigMapperFeatureType InNodeType, UEdGraphPin* InFromPin, const FVector2f& InLocation, bool bSelectNewNode /*= true*/, const FString InDesiredNodeName)
{
	if (!WeakDefinition.IsValid())
	{
		return nullptr;
	}

	if (!InDesiredNodeName.IsEmpty())
	{
		// DesiredNodeName is expected to be unique. If it is not, no node should be created.
		if (InNodeType == ERigMapperFeatureType::Output || InNodeType == ERigMapperFeatureType::NullOutput)
		{
			if (FindOutputNodeByName(InDesiredNodeName))
			{
				return nullptr;
			}
		}
		else
		{
			if (FindFeatureNodeByName(InDesiredNodeName))
			{
				return nullptr;
			}
		}
	}
	FString FromPinName = TEXT("");
	if (InFromPin && InFromPin->GetOwningNode())
	{
		FromPinName = Cast<URigMapperDefinitionEditorGraphNode>(InFromPin->GetOwningNode())->NodeName;
	}
	URigMapperDefinitionEditorGraphNode* NewNode = NewObject<URigMapperDefinitionEditorGraphNode>(
		this, GetGraphNodeClassForFeatureType(InNodeType), NAME_None, RF_Transactional);
	this->AddNode(NewNode, /*bUserAction=*/ false, /*bSelectNewNode=*/ bSelectNewNode);
	NewNode->CreateNewGuid();
	NewNode->PostPlacedNewNode();
	NewNode->NodePosX = InLocation.X;
	NewNode->NodePosY = InLocation.Y;
	// Create unique feature (node) name.
	FString NodeName = InDesiredNodeName;
	if (NodeName == TEXT(""))
	{
		// Generate new unique node name from pin (if provided).
		if (InNodeType != ERigMapperFeatureType::Input && InNodeType != ERigMapperFeatureType::Output && InNodeType != ERigMapperFeatureType::NullOutput)
		{
			// Only feature types can propagate names in chains.
			NodeName = FromPinName;
		}
		TArray<FString> ExistingNames;
		GetExistingNodeNames(InNodeType, ExistingNames);
		NodeName = FRigMapperUtils::GenerateUniqueFeatureName(ExistingNames, NodeName, InNodeType);
	}
	if (InNodeType != ERigMapperFeatureType::Input && InNodeType != ERigMapperFeatureType::NullOutput)
	{
		UEdGraphPin* InPin = NewNode->CreateInputPin();
		InPin->bHidden = false;
	}
	FString InputNodeName = TEXT("");
	if (InFromPin && InFromPin->Direction == EGPD_Output)
	{
		InputNodeName = FromPinName;
	}
	if (InNodeType != ERigMapperFeatureType::Output && InNodeType != ERigMapperFeatureType::NullOutput)
	{
		UEdGraphPin* OutPin = NewNode->CreateOutputPin();
		OutPin->bHidden = false;
	}
	if (InNodeType == ERigMapperFeatureType::WeightedSum)
	{
		if (URigMapperDefinitionEditorGraphNode_WeightedSum* WsNode = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(NewNode))
		{
			WsNode->WeightedInputs.Add(FRigMapperWsInput(InputNodeName, 0.0));
		}
	}
	else if (InNodeType == ERigMapperFeatureType::Multiply)
	{
		// Multiply features require at least 2 inputs.
		UEdGraphPin* InPin = NewNode->CreateInputPin();
		InPin->bHidden = false;
	}
	else if (InNodeType == ERigMapperFeatureType::MathOp)
	{
		if (URigMapperDefinitionEditorGraphNode_MathOp* MathNode = Cast<URigMapperDefinitionEditorGraphNode_MathOp>(NewNode))
		{
			FRigMapperMathInput& MathInput = MathNode->Inputs.AddDefaulted_GetRef();
			MathInput.NodeName = InputNodeName;

			// Default operation (Min) requires 2 inputs
			UEdGraphPin* InPin = NewNode->CreateInputPin();
			InPin->bHidden = false;
			MathNode->Inputs.AddDefaulted();
		}
	}
	NewNode->SetupNode(NodeName, InNodeType);
	AddNodeToMap(InNodeType, NodeName, NewNode);

	if (InFromPin)
	{
		const UEdGraphSchema* GraphSchema = GetSchema();
		if (InFromPin->Direction == EGPD_Output)
		{
			const TArray<UEdGraphPin*>& Pins = NewNode->GetInputPins();
			if (Pins.Num() > 0)
			{
				InFromPin->MakeLinkTo(Pins[0]);
			}
		}
		else
		{
			UEdGraphPin* OutPin = NewNode->GetOutputPin();
			if (OutPin)
			{
				InFromPin->BreakAllPinLinks();
				OutPin->MakeLinkTo(InFromPin);
				Cast<URigMapperDefinitionEditorGraphNode>(InFromPin->GetOwningNode())->RelinkFeature(NodeName, InFromPin);
			}
		}
	}
	NewNode->UpdateNodeFields();
	MarkDefinitionOutOfSync();
	// Notify listeners that new node is created.
	OnGraphStructureUpdated.Broadcast();
	return NewNode;
}

void URigMapperDefinitionEditorGraph::RemoveNodes(const TArray<UEdGraphNode*>& InNodes)
{
	const UEdGraphSchema* GraphSchema = GetSchema();
	Modify();
	bool bDeletedDefinitionNode = false;
	for (UEdGraphNode* Node : InNodes)
	{
		if (!Node)
		{
			continue;
		}
		if (Cast<URigMapperDefinitionEditorGraphNode>(Node))
		{
			bDeletedDefinitionNode = true;
		}
		if (GraphSchema)
		{
			GraphSchema->SafeDeleteNodeFromGraph(this, Node);
		}
		Node->Modify();
		Node->DestroyNode();
	}
	if (bDeletedDefinitionNode)
	{
		MarkDefinitionOutOfSync();
	}
	NotifyGraphChanged();
	OnGraphStructureUpdated.Broadcast();
}

void URigMapperDefinitionEditorGraph::LayoutNodeRec(URigMapperDefinitionEditorGraphNode* InNode, double InputsWidth, double PosY, TArray<URigMapperDefinitionEditorGraphNode*>& LayedOutNodes) const
{
	const int32 NodeMarginX = 25;
	const int32 NodeMarginY = 12;
	
	URigMapperDefinitionEditorGraphNode* LinkedNode = nullptr;
	double SubGraphHeight = 0;
	
	for (UEdGraphPin* InPin : InNode->GetInputPins())
	{ 
		for (const UEdGraphPin* OutPin : InPin->LinkedTo)
		{
			LinkedNode = Cast<URigMapperDefinitionEditorGraphNode>(OutPin->GetOwningNode());
			if (!LayedOutNodes.Contains(LinkedNode))
			{
				LayedOutNodes.Add(LinkedNode);

				const double DesiredPosY =  PosY + SubGraphHeight;
				LayoutNodeRec(LinkedNode, InputsWidth, DesiredPosY, LayedOutNodes);
				SubGraphHeight += LinkedNode->GetDimensions().Y + LinkedNode->GetMargin().Y + (LinkedNode->NodePosY - DesiredPosY);
			}

			const double TargetPosX = LinkedNode->NodePosX + LinkedNode->GetDimensions().X + LinkedNode->GetMargin().X; 
			if (TargetPosX > InNode->NodePosX)
			{
				InNode->NodePosX = TargetPosX;
			}
		}
	}
	
	InNode->NodePosY = PosY;

	const FVector2D& Dimensions = InNode->GetDimensions();
	FVector2D Margin = { NodeMarginX, NodeMarginY };
	
	if (InNode->GetNodeType() == ERigMapperFeatureType::Input)
	{
		InNode->NodePosX = 0;
		Margin.X += InputsWidth - Dimensions.X;
	}
	else if (InNode->GetNodeType() == ERigMapperFeatureType::Output)
	{
		Margin.X = 0;
	}
	else if (InNode->GetNodeType() == ERigMapperFeatureType::NullOutput)
	{
		Margin.X = 0;
	}
	else
	{
		InNode->NodePosX = FMath::Max(InNode->NodePosX, InputsWidth);
	}
	if (SubGraphHeight > Dimensions.Y + Margin.Y)
	{
		const double Offset = SubGraphHeight / 2 - (Dimensions.Y + Margin.Y) / 2;

		Margin.Y += Offset;
		InNode->NodePosY += Offset;
	}

	InNode->SetMargin(Margin);
}

void URigMapperDefinitionEditorGraph::ForgetRebuildCommentMembers(const UEdGraphNode_Comment* InComment)
{
	RebuildCommentMembers.RemoveAll([InComment](const FRebuildCommentMembers& InRebuilt)
	{
		return InRebuilt.Comment.Node.Get() == InComment;
	});
}

void URigMapperDefinitionEditorGraph::LayoutNodes() const
{
	// Comments are sized around nodes only when created, so record what each one encloses now and
	// refit it after the nodes move; otherwise the boxes stay put while their contents are rearranged.
	const TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> CommentContents = CollectCommentContentsWithRebuildMembers();
	RebuildCommentMembers.Reset();
	LayoutNodes(CommentContents);
}

TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> URigMapperDefinitionEditorGraph::CollectCommentContentsWithRebuildMembers() const
{
	TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> CommentContents = CollectCommentContents(true);
	for (const FRebuildCommentMembers& Rebuilt : RebuildCommentMembers)
	{
		UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Rebuilt.Comment.Node.Get());
		if (!Comment || !Rebuilt.Comment.IsUnmoved() || Rebuilt.Size != FIntPoint(Comment->NodeWidth, Comment->NodeHeight)
			|| !Nodes.Contains(Comment))
		{
			continue;
		}
		int32 ContentIndex = CommentContents.IndexOfByPredicate([Comment](const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& Content)
		{
			return Content.Key == Comment;
		});
		if (ContentIndex == INDEX_NONE)
		{
			ContentIndex = CommentContents.Emplace(Comment, TArray<UEdGraphNode*>());
		}
		for (const FRebuildPlacedNode& Member : Rebuilt.Members)
		{
			UEdGraphNode* Node = Member.Node.Get();
			if (Member.IsUnmoved() && Nodes.Contains(Node))
			{
				CommentContents[ContentIndex].Value.AddUnique(Node);
			}
		}
		if (CommentContents[ContentIndex].Value.IsEmpty())
		{
			CommentContents.RemoveAt(ContentIndex);
		}
	}
	return CommentContents;
}

void URigMapperDefinitionEditorGraph::LayoutNodes(const TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>>& InCommentContents) const
{
	// Layout works off cached node dimensions. Widgets measure themselves, but only once created and
	// visible - until then a node holds the default size and a long title overlaps its neighbors.
	// Pull real sizes from any live widgets before computing positions.
	if (TSharedPtr<SGraphEditor> GraphEditor = SGraphEditor::FindGraphEditorForGraph(this))
	{
		if (SGraphPanel* GraphPanel = GraphEditor->GetGraphPanel())
		{
			for (UEdGraphNode* Node : Nodes)
			{
				URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
				if (!RigMapperNode)
				{
					continue;
				}
				if (TSharedPtr<SGraphNode> NodeWidget = GraphPanel->GetNodeWidgetFromGuid(Node->NodeGuid))
				{
					NodeWidget->SlatePrepass();
					RigMapperNode->SetDimensions(NodeWidget->GetDesiredSize());
				}
			}
		}
	}

	double InputsMaxWidth = 0;

	const int32 InputMarginX = 50;
	for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& InputNode : InputNodes)
	{
		const FVector2D& NodeDimensions = InputNode.Value->GetDimensions();

		if (NodeDimensions.X > InputsMaxWidth)
		{
			InputsMaxWidth = NodeDimensions.X;
		}
	}
	InputsMaxWidth += InputMarginX;

	double MaxPosX = 0;
	TArray<URigMapperDefinitionEditorGraphNode*> LayedOutNodes;

	double PosY = 0;
	const int32 SubGraphMarginY = 25;
	
	for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Output : OutputNodes)
	{
		LayoutNodeRec(Output.Value, InputsMaxWidth, PosY, LayedOutNodes);
		PosY = Output.Value->NodePosY + Output.Value->GetDimensions().Y + Output.Value->GetMargin().Y + SubGraphMarginY;
		if (Output.Value->NodePosX > MaxPosX)
		{
			MaxPosX = Output.Value->NodePosX;
		}
	}
	
	const int32 OutputMarginX = 50;
	for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Output : OutputNodes)
	{
		Output.Value->NodePosX = MaxPosX + OutputMarginX;
		 for (UEdGraphPin* InPin : Output.Value->GetInputPins())
		 {
		 	for (const UEdGraphPin* OutPin : InPin->LinkedTo)
		 	{
		 		URigMapperDefinitionEditorGraphNode* LinkedNode = Cast<URigMapperDefinitionEditorGraphNode>(OutPin->GetOwningNode());
				
		 		if (LinkedNode && !LinkedNode->GetInputPins().IsEmpty())
		 		{
		 			LinkedNode->NodePosX = Output.Value->NodePosX - (LinkedNode->GetDimensions().X + LinkedNode->GetMargin().X + OutputMarginX);
		 		}
		 	}
		 }
	}

	// Layout nodes not related to any output
	auto LayoutOrphanNodes = [this, &LayedOutNodes, &PosY, InputsMaxWidth, SubGraphMarginY](const TMap<FString, URigMapperDefinitionEditorGraphNode*>& NodeMap, double OverridePosX = -1.0)
		{
			for (const TPair<FString, URigMapperDefinitionEditorGraphNode*>& Node : NodeMap)
			{
				if (!LayedOutNodes.Contains(Node.Value))
				{
					if (OverridePosX >= 0.0)
					{
						Node.Value->NodePosX = OverridePosX;
					}
					LayoutNodeRec(Node.Value, InputsMaxWidth, PosY, LayedOutNodes);
					PosY = Node.Value->NodePosY + Node.Value->GetDimensions().Y + Node.Value->GetMargin().Y + SubGraphMarginY;
				}
			}
		};

	LayoutOrphanNodes(SDKNodes);
	LayoutOrphanNodes(WSNodes);
	LayoutOrphanNodes(MathNodes);
	LayoutOrphanNodes(MultiplyNodes);
	LayoutOrphanNodes(InputNodes);
	LayoutOrphanNodes(NullOutputNodes, MaxPosX + OutputMarginX);

	// The refit box can also cover nodes the layout placed between the comment's nodes; those are then enclosed
	// too, which is what the graph editor shows and moves with the comment.
	for (const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& CommentContent : InCommentContents)
	{
		URigMapperDefinitionEditorGraphSchema::FitCommentAroundNodes(CommentContent.Key, CommentContent.Value);
	}
}

TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> URigMapperDefinitionEditorGraph::CollectCommentContents(bool bIncludeFittedNodes) const
{
	TArray<TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>> CommentContents;
	for (UEdGraphNode* Node : Nodes)
	{
		UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node);
		if (!CommentNode)
		{
			continue;
		}
		TArray<UEdGraphNode*> EnclosedNodes;
		for (UEdGraphNode* OtherNode : Nodes)
		{
			const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(OtherNode);
			if (!RigMapperNode)
			{
				continue;
			}
			const bool bFitted = bIncludeFittedNodes
				&& URigMapperDefinitionEditorGraphSchema::IsRectUnderComment(*CommentNode, *OtherNode, RigMapperNode->GetDimensions());
			if (bFitted || URigMapperDefinitionEditorGraphSchema::IsNodeUnderComment(*CommentNode, *OtherNode))
			{
				EnclosedNodes.Add(OtherNode);
			}
		}
		if (!EnclosedNodes.IsEmpty())
		{
			CommentContents.Emplace(CommentNode, MoveTemp(EnclosedNodes));
		}
	}
	return CommentContents;
}

void URigMapperDefinitionEditorGraph::RemoveDefinitionNodes()
{
	// Comment boxes exist only in the graph, so ConstructNodes cannot recreate them from the definition.
	TArray<UEdGraphNode*> NodesToRemove = Nodes;
	NodesToRemove.RemoveAll([](const UEdGraphNode* Node) { return Node && Node->IsA<UEdGraphNode_Comment>(); });
	
	for (int32 NodeIndex = 0; NodeIndex < NodesToRemove.Num(); ++NodeIndex)
	{
		RemoveNode(NodesToRemove[NodeIndex]);
	}

	Nodes.RemoveAll([](const UEdGraphNode* Node) { return !Node || !Node->IsA<UEdGraphNode_Comment>(); });
	InputNodes.Reset();
	SDKNodes.Reset();
	WSNodes.Reset();
	MultiplyNodes.Reset();
	MathNodes.Reset();
	OutputNodes.Reset();
	NullOutputNodes.Reset();
}
