// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectGraph.h"

#include "CustomizableObjectSchemaActions.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Hash/xxhash.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectGraph)

class UObject;


namespace UE::Mutable::Private
{
	struct FDeterministicFixupIdContext
	{
		int32 ScopeDepth = 0;
		const UEdGraphNode* SourceNode = nullptr;
		int32 Phase = FDeterministicFixupSourceScope::PostFixupPhase;
		int32 NumNodesCreated = 0;
	};

	static thread_local FDeterministicFixupIdContext DeterministicFixupIdContext;


	/** Hashes Value as UTF-8, so the result does not depend on the size of TCHAR. FName comparison ignores case, so callers pass names case-folded. */
	static void UpdateFixupHashWithString(FXxHash128Builder& Hasher, const FString& Value)
	{
		const auto Utf8Value = StringCast<UTF8CHAR>(*Value, Value.Len());
		const int32 Length = Utf8Value.Length();
		Hasher.Update(&Length, sizeof(Length));
		Hasher.Update(Utf8Value.Get(), Length * sizeof(UTF8CHAR));
	}


	/**
	 * Maps HashHigh to A and B and HashLow to C and D, most significant word first, and sets the same version and variant bits
	 * as FGuid::NewGuidFromHash.
	 */
	static FGuid MakeFixupGuidFromHash(const FXxHash128& Hash)
	{
		const uint32 A = static_cast<uint32>(Hash.HashHigh >> 32);
		const uint32 B = (static_cast<uint32>(Hash.HashHigh) & ~0x0000F000U) | 0x00003000U; // Version 3 (name-based)
		const uint32 C = (static_cast<uint32>(Hash.HashLow >> 32) & ~0xC0000000U) | 0x80000000U; // Variant 1 (RFC 4122 UUID)
		const uint32 D = static_cast<uint32>(Hash.HashLow);
		return FGuid(A, B, C, D);
	}


	FDeterministicFixupIdScope::FDeterministicFixupIdScope()
		: PreviousSourceNode(DeterministicFixupIdContext.SourceNode)
		, PreviousPhase(DeterministicFixupIdContext.Phase)
		, PreviousNumNodesCreated(DeterministicFixupIdContext.NumNodesCreated)
	{
		// A fixup can load another Customizable Object, whose graph runs its own fixups on this thread.
		++DeterministicFixupIdContext.ScopeDepth;
		DeterministicFixupIdContext.SourceNode = nullptr;
		DeterministicFixupIdContext.Phase = FDeterministicFixupSourceScope::PostFixupPhase;
		DeterministicFixupIdContext.NumNodesCreated = 0;
	}


	FDeterministicFixupIdScope::~FDeterministicFixupIdScope()
	{
		--DeterministicFixupIdContext.ScopeDepth;
		DeterministicFixupIdContext.SourceNode = PreviousSourceNode;
		DeterministicFixupIdContext.Phase = PreviousPhase;
		DeterministicFixupIdContext.NumNodesCreated = PreviousNumNodesCreated;
	}


	FDeterministicFixupSourceScope::FDeterministicFixupSourceScope(const UEdGraphNode& SourceNode, int32 Phase)
		: PreviousSourceNode(DeterministicFixupIdContext.SourceNode)
		, PreviousPhase(DeterministicFixupIdContext.Phase)
		, PreviousNumNodesCreated(DeterministicFixupIdContext.NumNodesCreated)
	{
		DeterministicFixupIdContext.SourceNode = &SourceNode;
		DeterministicFixupIdContext.Phase = Phase;
		DeterministicFixupIdContext.NumNodesCreated = 0;
	}


	FDeterministicFixupSourceScope::~FDeterministicFixupSourceScope()
	{
		DeterministicFixupIdContext.SourceNode = PreviousSourceNode;
		DeterministicFixupIdContext.Phase = PreviousPhase;
		DeterministicFixupIdContext.NumNodesCreated = PreviousNumNodesCreated;
	}


	bool IsRunningDeterministicFixup()
	{
		return DeterministicFixupIdContext.ScopeDepth > 0;
	}


	void MakeFixupPinIdDeterministic(UEdGraphPin& NewPin)
	{
		if (!IsRunningDeterministicFixup())
		{
			return;
		}

		const UEdGraphNode* OwningNode = NewPin.GetOwningNodeUnchecked();
		if (!OwningNode)
		{
			return;
		}

		// Generate a new guid whenever the hashed input changes, so a new scheme can never reproduce ids minted by an old one.
		static constexpr FGuid FixupPinIdVersion(0xE3FD2888U, 0xB2154B63U, 0x859CD544U, 0x7241538CU);

		for (uint32 Attempt = 0; ; ++Attempt)
		{
			FXxHash128Builder Hasher;
			Hasher.Update(&FixupPinIdVersion, sizeof(FGuid));

			UpdateFixupHashWithString(Hasher, OwningNode->GetName().ToLower());
			Hasher.Update(&OwningNode->NodeGuid, sizeof(FGuid));

			UpdateFixupHashWithString(Hasher, NewPin.PinName.ToString().ToLower());

			const uint8 Direction = static_cast<uint8>(NewPin.Direction.GetValue());
			Hasher.Update(&Direction, sizeof(Direction));

			// The ids of the pins the node already has keep the result distinct from the old pins a reconstruct is about to replace,
			// and from pins created earlier by the same fixup. A fixup that removes a pin and recreates it with an otherwise
			// identical pin list gets the removed pin's id back, so stale references to it resolve to the replacement.
			for (const UEdGraphPin* Pin : OwningNode->Pins)
			{
				if (Pin && Pin != &NewPin)
				{
					Hasher.Update(&Pin->PinId, sizeof(FGuid));
				}
			}

			// Only a retry hashes the attempt.
			if (Attempt > 0)
			{
				Hasher.Update(&Attempt, sizeof(Attempt));
			}

			const FGuid NewPinId = MakeFixupGuidFromHash(Hasher.Finalize());
			const bool bIsUsed = OwningNode->Pins.ContainsByPredicate([&NewPin, &NewPinId](const UEdGraphPin* Pin)
			{
				return Pin && Pin != &NewPin && Pin->PinId == NewPinId;
			});

			if (!bIsUsed)
			{
				NewPin.PinId = NewPinId;
				return;
			}
		}
	}


	void CreateNewNodeGuid(UEdGraphNode& Node)
	{
		if (!IsRunningDeterministicFixup())
		{
			Node.CreateNewGuid();
			return;
		}

		// Generate a new guid whenever the hashed input changes, so a new scheme can never reproduce guids minted by an old one.
		static constexpr FGuid FixupNodeGuidVersion(0xB669CF44U, 0xB5E8416FU, 0xBA9AD9DAU, 0xA16FC21FU);

		FDeterministicFixupIdContext& Context = DeterministicFixupIdContext;
		const int32 CreationIndex = Context.NumNodesCreated++;

		const UObject* Outer = Node.GetOuter();
		const UEdGraph* Graph = Cast<UEdGraph>(Outer);

		for (uint32 Attempt = 0; ; ++Attempt)
		{
			FXxHash128Builder Hasher;
			Hasher.Update(&FixupNodeGuidVersion, sizeof(FGuid));

			// The outer path keeps the result distinct between assets that share node guids, such as duplicated assets.
			UpdateFixupHashWithString(Hasher, Outer ? Outer->GetPathName().ToLower() : FString());

			// The source node, phase and creation index tell apart every node created by fixups during one load.
			if (Context.SourceNode)
			{
				UpdateFixupHashWithString(Hasher, Context.SourceNode->GetName().ToLower());
				Hasher.Update(&Context.SourceNode->NodeGuid, sizeof(FGuid));
			}

			Hasher.Update(&Context.Phase, sizeof(Context.Phase));
			Hasher.Update(&CreationIndex, sizeof(CreationIndex));
			UpdateFixupHashWithString(Hasher, Node.GetClass()->GetPathName().ToLower());
			Hasher.Update(&Attempt, sizeof(Attempt));

			const FGuid NewGuid = MakeFixupGuidFromHash(Hasher.Finalize());
			const bool bIsUsed = Graph && Graph->Nodes.ContainsByPredicate([&Node, &NewGuid](const UEdGraphNode* OtherNode)
			{
				return OtherNode && OtherNode != &Node && OtherNode->NodeGuid == NewGuid;
			});

			if (!bIsUsed)
			{
				Node.NodeGuid = NewGuid;
				return;
			}
		}
	}


	FName MakeNewNodeName(UObject& Graph, const UEdGraphNode& NodeTemplate)
	{
		if (!IsRunningDeterministicFixup())
		{
			return NAME_None;
		}

		// The suffix counter of an outer starts at zero and skips names in use, so it only depends on the graph content.
		return MakeUniqueObjectName(&Graph, NodeTemplate.GetClass());
	}
}


UCustomizableObjectGraph::UCustomizableObjectGraph()
	: Super()
{
	Schema = UEdGraphSchema_CustomizableObject::StaticClass();
}


void UCustomizableObjectGraph::PostLoad()
{
	Super::PostLoad();

	// TODO UE-222779 If compatibility code has to be executed, loaded the full hierarchy and in sync the BackwardsCompatibleFixup 

	// Make sure all nodes have finished loading.
	for (UEdGraphNode* Node : Nodes)
	{
		if (UCustomizableObjectNode* CustomizableObjectNode = Cast<UCustomizableObjectNode>(Node))
		{
			CustomizableObjectNode->ConditionalPostLoad();
		}
	}
	
	// Remove any null links
	//
	// Links can become null if the node they're linked to can't be loaded
	for (UEdGraphNode* Node : Nodes)
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			Pin->LinkedTo.RemoveAll([](UEdGraphPin* Other) { return Other == nullptr; });
		}
	}
}


void UCustomizableObjectGraph::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	UE::Mutable::Private::FDeterministicFixupIdScope DeterministicIdScope;

	TArray<TObjectPtr<UEdGraphNode>> NodesCopy = Nodes; // Copy to be able to remove nodes inside the BackwardsCompatibleFixup.
	for (UEdGraphNode* Node : NodesCopy)
	{
		if (UCustomizableObjectNode* CustomizableObjectNode = Cast<UCustomizableObjectNode>(Node))
		{
			UE::Mutable::Private::FDeterministicFixupSourceScope DeterministicSourceScope(*CustomizableObjectNode, CustomizableObjectCustomVersion);

			TArray<UEdGraphPin*> PinsCopy = CustomizableObjectNode->GetAllPins(); // Copy to be able to remove pins inside the BackwardsCompatibleFixup.
			for (UEdGraphPin* Pin : PinsCopy)
			{
				if (!Pin)
				{
					continue;
				}
					
				UCustomizableObjectNodePinData* PinData = CustomizableObjectNode->GetPinData(*Pin);
				if (!PinData)
				{
					continue;
				}
					
				PinData->BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
			}
				
			CustomizableObjectNode->BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
		}
	}
}


void UCustomizableObjectGraph::PostBackwardsCompatibleFixup()
{
	UE::Mutable::Private::FDeterministicFixupIdScope DeterministicIdScope;

	// Do any additional work which require nodes to be valid (i.e., have executed BackwardsCompatibleFixup).
	TArray<TObjectPtr<UEdGraphNode>> NodesCopy = Nodes; // Copy to be able to remove nodes inside the PostBackwardsCompatibleFixup.
	for (UEdGraphNode* Node : NodesCopy)
	{
		if (UCustomizableObjectNode* CustomizableObjectNode = Cast<UCustomizableObjectNode>(Node))
		{
			UE::Mutable::Private::FDeterministicFixupSourceScope DeterministicSourceScope(*CustomizableObjectNode, UE::Mutable::Private::FDeterministicFixupSourceScope::PostFixupPhase);

			CustomizableObjectNode->PostBackwardsCompatibleFixup();
		}
	}
}


void UCustomizableObjectGraph::NotifyNodeIdChanged(const FGuid& OldGuid, const FGuid& NewGuid)
{
	NotifiedNodeIdsMap.FindOrAdd(OldGuid) = NewGuid;

	if (TSet<FGuid>* NodesToNotify = NodesToNotifyMap.Find(OldGuid))
	{
		for (FGuid& NodeId : *NodesToNotify)
		{
			for (int32 i = 0; i < Nodes.Num(); ++i)
			{
				if (Nodes[i]->NodeGuid == NodeId)
				{
					if (UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(Nodes[i]))
					{
						Node->UpdateReferencedNodeId(NewGuid);
					}
				}
			}
		}

		NodesToNotify->Empty();
	}
}

FGuid UCustomizableObjectGraph::RequestNotificationForNodeIdChange(const FGuid& OldGuid, const FGuid& NodeToNotifyGuid)
{
	if (const FGuid* Value = NotifiedNodeIdsMap.Find(OldGuid))
	{
		return *Value;
	}

	NodesToNotifyMap.FindOrAdd(OldGuid).Add(NodeToNotifyGuid);
	return OldGuid;
}


void UCustomizableObjectGraph::PostRename(UObject* OldOuter, const FName OldName)
{
	// Regenerate the Base Object Guid
	TArray<UCustomizableObjectNodeObject*> ObjectNodes;
	GetNodesOfClass<UCustomizableObjectNodeObject>(ObjectNodes);

	for (UCustomizableObjectNodeObject* ObjectNode : ObjectNodes)
	{
		if (ObjectNode->bIsBase)
		{
			ObjectNode->Identifier = FGuid::NewGuid();
			break;
		}
	}
}


bool UCustomizableObjectGraph::IsEditorOnly() const
{
	return true;
}


void UCustomizableObjectGraph::PostDuplicate(bool bDuplicateForPIE)
{
	// In BeginPostDuplicate, nodes can call RequestNotificationForNodeIdChange
	for (UEdGraphNode* Node : Nodes)
	{
		if (UCustomizableObjectNode* CustomizableObjectNode = Cast<UCustomizableObjectNode>(Node))
		{
			CustomizableObjectNode->BeginPostDuplicate(bDuplicateForPIE);
		}
	}

	TMap<FGuid, FGuid> NewGuids;

	for (UEdGraphNode* Node : Nodes)
	{
		// Generate new Guid
		const FGuid NewGuid = FGuid::NewGuid();
		NewGuids.Add(Node->NodeGuid) = NewGuid;

		// Notify Guid is going to change. Recive the new Guid
		NotifyNodeIdChanged(Node->NodeGuid, NewGuid);
	}

	// Chenge all nodes Guids
	for (UEdGraphNode* Node : Nodes)
	{
		Node->NodeGuid = NewGuids[Node->NodeGuid];
	}

	Super::PostDuplicate(bDuplicateForPIE);
}


void UCustomizableObjectGraph::AddEssentialGraphNodes()
{
	if (!IsMacro())
	{
		// Check whether the graph has a base node and create one if it doesn't since it is required
		bool bGraphHasBase = false;

		for (const TObjectPtr<UEdGraphNode>& AuxNode : Nodes)
		{
			UCustomizableObjectNodeObject* CustomizableObjectNodeObject = Cast<UCustomizableObjectNodeObject>(AuxNode);

			if (CustomizableObjectNodeObject && CustomizableObjectNodeObject->bIsBase)
			{
				bGraphHasBase = true;
				break;
			}
		}

		if (!bGraphHasBase)
		{
			UCustomizableObjectNodeObject* NodeTemplate = NewObject<UCustomizableObjectNodeObject>();
			FCustomizableObjectSchemaAction_NewNode::CreateNode(this, nullptr, FVector2D::ZeroVector, Cast<UEdGraphNode>(NodeTemplate));
		}
	}
	else
	{
		UCustomizableObjectMacro* ParentMacro = Cast<UCustomizableObjectMacro>(GetOuter());
		check(ParentMacro);

		UCustomizableObjectNodeTunnel* InputNode = NewObject<UCustomizableObjectNodeTunnel>();
		InputNode->bIsInputNode = true;
		InputNode->ParentMacro = ParentMacro;

		UCustomizableObjectNodeTunnel* OutputNode = NewObject<UCustomizableObjectNodeTunnel>();
		OutputNode->bIsInputNode = false;
		OutputNode->ParentMacro = ParentMacro;

		FVector2D InputNodePos = FVector2D(-100.0f, 0.0f);
		FVector2D OutputNodePos = FVector2D(100.0f, 0.0f);
		FCustomizableObjectSchemaAction_NewNode::CreateNode(this, nullptr, InputNodePos, Cast<UEdGraphNode>(InputNode));
		FCustomizableObjectSchemaAction_NewNode::CreateNode(this, nullptr, OutputNodePos, Cast<UEdGraphNode>(OutputNode));
	}
}


bool UCustomizableObjectGraph::IsMacro() const
{
	UObject* Outer = GetOuter();
	check(Outer);

	return Cast<UCustomizableObjectMacro>(Outer) != nullptr;
}
