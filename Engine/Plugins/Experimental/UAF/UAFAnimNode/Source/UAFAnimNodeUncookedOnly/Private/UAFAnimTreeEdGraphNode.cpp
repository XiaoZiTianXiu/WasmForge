// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeEdGraphNode.h"

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "Algo/AllOf.h"
#include "EdGraph/EdGraphPin.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/TransactionObjectEvent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeEdGraphNode)

#define LOCTEXT_NAMESPACE "UAFAnimTreeEdGraphNode"

DEFINE_LOG_CATEGORY_STATIC(LogUAFAnimTreeGraphNode, Log, All);

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Private
{
	static const FUAFChildNodeEntry* FindEntryForPin(const UScriptStruct* DescStruct, const UEdGraphPin& Pin)
	{
		for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(DescStruct))
		{
			if (Entry.Name == Pin.PinName)
			{
				return &Entry;
			}
		}

		return nullptr;
	}

	// A link is live when its target pin exists and the node that owns the target still holds it
	static bool IsLiveLink(const UEdGraphPin* OtherPin)
	{
		const UEdGraphNode* OtherPinNode = OtherPin ? OtherPin->GetOwningNodeUnchecked() : nullptr;
		return OtherPinNode != nullptr && OtherPinNode->Pins.Contains(OtherPin);
	}
}

const FName UUAFAnimTreeEdGraphNode::PosePinName("Pose");

UUAFAnimTreeEdGraphNode::UUAFAnimTreeEdGraphNode()
{
	bDisableOrphanPinSaving = true;
}

UEdGraphPin* UUAFAnimTreeEdGraphNode::GetOutputPin() const
{
	return FindPin(PosePinName, EGPD_Output);
}

UEdGraphPin* UUAFAnimTreeEdGraphNode::GetInputPin(FName EntryName) const
{
	return FindPin(EntryName, EGPD_Input);
}

void UUAFAnimTreeEdGraphNode::GetInputPins(TArray<UEdGraphPin*>& OutPins) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	OutPins.Reset();

	// Driven by the entry list rather than the Pins array, so the order always matches the descriptor's property order
	for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(NodeData.GetScriptStruct()))
	{
		if (UEdGraphPin* Pin = FindPin(Entry.Name, EGPD_Input))
		{
			OutPins.Add(Pin);
		}
	}
}

void UUAFAnimTreeEdGraphNode::SanitizeChildNodeEntries()
{
	using namespace UE::UAF;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	if (!NodeData.IsValid())
	{
		return;
	}

	uint8* DescMemory = NodeData.GetMutableMemory();
	for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(NodeData.GetScriptStruct()))
	{
		if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
		{
			*Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(DescMemory) = FUAFAnimNodeDescEx();
		}
		else
		{
			Entry.Property->ContainerPtrToValuePtr<FInstancedStruct>(DescMemory)->Reset();
		}
	}

	SyncNodeName();
}

void UUAFAnimTreeEdGraphNode::SyncNodeName()
{
	if (NodeData.IsValid())
	{
		NodeData.GetMutable().NodeName = GetFName();
	}
}

void UUAFAnimTreeEdGraphNode::PostRename(UObject* OldOuter, const FName OldName)
{
	Super::PostRename(OldOuter, OldName);

	SyncNodeName();
}

void UUAFAnimTreeEdGraphNode::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);

	SyncNodeName();
}

void UUAFAnimTreeEdGraphNode::PostPlacedNewNode()
{
	Super::PostPlacedNewNode();

	SyncNodeName();
}

void UUAFAnimTreeEdGraphNode::PostPasteNode()
{
	Super::PostPasteNode();

	SyncNodeName();
}

void UUAFAnimTreeEdGraphNode::MarkGraphModifiedForCompile()
{
	if (UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph())
	{
		Graph->MarkModifiedForCompile();
	}
}

UUAFAnimTreeEdGraph* UUAFAnimTreeEdGraphNode::GetAnimTreeGraph() const
{
	return Cast<UUAFAnimTreeEdGraph>(GetGraph());
}

const UObject* UUAFAnimTreeEdGraphNode::GetNodeAsset() const
{
	if (const UE::UAF::FUAFAnimNodeDesc* Desc = NodeData.GetPtr<UE::UAF::FUAFAnimNodeDesc>())
	{
		if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(Desc))
		{
			return HasAsset->GetAsset();
		}
	}

	return nullptr;
}

FName UUAFAnimTreeEdGraphNode::GetAssetPropertyName() const
{
	if (const UE::UAF::FUAFAnimNodeDesc* Desc = NodeData.GetPtr<UE::UAF::FUAFAnimNodeDesc>())
	{
		if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(Desc))
		{
			return HasAsset->GetAssetPropertyName();
		}
	}

	return NAME_None;
}

bool UUAFAnimTreeEdGraphNode::IsAssetBacked() const
{
	if (const UE::UAF::FUAFAnimNodeDesc* Desc = NodeData.GetPtr<UE::UAF::FUAFAnimNodeDesc>())
	{
		return UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(Desc) != nullptr;
	}

	return false;
}

bool UUAFAnimTreeEdGraphNode::ShowAssetWidget() const
{
	if (const UE::UAF::FUAFAnimNodeDesc* Desc = NodeData.GetPtr<UE::UAF::FUAFAnimNodeDesc>())
	{
		if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(Desc))
		{
			return HasAsset->ShowAssetWidget();
		}
	}

	return false;
}

void UUAFAnimTreeEdGraphNode::AddCompilerMessage(EMessageSeverity::Type Severity, FString Message)
{
	CompilerMessages.Emplace(Severity, MoveTemp(Message));
	RefreshInheritedCompilerMessage();
}

void UUAFAnimTreeEdGraphNode::ClearCompilerMessages()
{
	CompilerMessages.Reset();
	RefreshInheritedCompilerMessage();
}

void UUAFAnimTreeEdGraphNode::RefreshInheritedCompilerMessage()
{
	bHasCompilerMessage = !CompilerMessages.IsEmpty();

	if (CompilerMessages.IsEmpty())
	{
		ErrorType = EMessageSeverity::Info;
		ErrorMsg.Reset();
		return;
	}

	int32 WorstSeverity = CompilerMessages[0].Severity;
	TArray<FString> Lines;
	Lines.Reserve(CompilerMessages.Num());

	for (const FUAFAnimTreeNodeMessage& CompilerMessage : CompilerMessages)
	{
		WorstSeverity = FMath::Min(WorstSeverity, CompilerMessage.Severity); // Low Severity is "worse"
		Lines.Add(CompilerMessage.Message);
	}

	ErrorType = WorstSeverity;
	ErrorMsg = FString::Join(Lines, TEXT("\n"));
}

void UUAFAnimTreeEdGraphNode::PostLoad()
{
	Super::PostLoad();

	// Must run before the sanitize below: that reads the descriptor's child entries, and an upgrade can
	// change which entries there are
	UpgradeNodeData();

	SanitizeChildNodeEntries();
}

void UUAFAnimTreeEdGraphNode::UpgradeNodeData()
{
	using namespace UE::UAF;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	if (!NodeData.IsValid())
	{
		return;
	}

	// An authored node keeps its children as pin links rather than on the descriptor, and the pins survive
	// a descriptor type change because AllocateDefaultPins only runs on a reconstruct. So a linked input
	// pin with no matching child entry is a connection the new descriptor type no longer accounts for
	const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(NodeData.GetScriptStruct());

	TArray<FName> ConnectedInputNames;

	// The inputs that each linked pin feeds, so a link that the reconstruct below drops can be logged. One output
	// can feed more than one input of this node, so the check after the reconstruct counts links per pin
	TMap<const UEdGraphPin*, TArray<FName>> InputLinks;

	for (const UEdGraphPin* Pin : Pins)
	{
		if (Pin == nullptr || Pin->Direction != EGPD_Input)
		{
			continue;
		}

		bool bHasLiveLink = false;
		for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
		{
			if (UE::UAF::UncookedOnly::AnimTreeGraph::Private::IsLiveLink(LinkedPin))
			{
				InputLinks.FindOrAdd(LinkedPin).Add(Pin->PinName);
				bHasLiveLink = true;
			}
		}

		if (!bHasLiveLink)
		{
			continue;
		}

		const bool bIsDeclared = Entries.ContainsByPredicate([Pin](const FUAFChildNodeEntry& Entry)
			{
				return Entry.Name == Pin->PinName;
			});

		if (!bIsDeclared)
		{
			ConnectedInputNames.Add(Pin->PinName);
		}
	}

	TInstancedStruct<FUAFAnimNodeDesc> Upgraded = NodeData.GetPtr()->Upgrade(ConnectedInputNames);
	if (!Upgraded.IsValid())
	{
		return;
	}

	const FString OldDescName = NodeData.GetScriptStruct()->GetName();

	Modify();
	NodeData = MoveTemp(Upgraded);

	// Pins follow the descriptor only on a reconstruct, and the replacement can declare a different set of
	// entries. Reconstruct matches what it keeps by name, so a link on a pin the replacement still declares
	// survives, and an entry the replacement adds gets the pin it needs
	ReconstructNode();

	// ReconstructNode puts a warning on the node for a link it drops, but the next compile clears that warning.
	// This runs from PostLoad, before anyone looks at the graph, so the log is the only record that lasts
	for (const TPair<const UEdGraphPin*, TArray<FName>>& InputLink : InputLinks)
	{
		TArray<FName, TInlineAllocator<2>> KeptInputNames;
		for (const UEdGraphPin* Pin : Pins)
		{
			if (Pin != nullptr && Pin->Direction == EGPD_Input && Pin->LinkedTo.Contains(InputLink.Key))
			{
				KeptInputNames.Add(Pin->PinName);
			}
		}

		// A kept link can move to a pin with a different name, so the count decides how many were dropped, and
		// the names only choose which ones to report
		int32 NumDropped = InputLink.Value.Num() - KeptInputNames.Num();
		for (const FName& OldInputName : InputLink.Value)
		{
			if (NumDropped <= 0)
			{
				break;
			}

			if (!KeptInputNames.Contains(OldInputName))
			{
				UE_LOGF(LogUAFAnimTreeGraphNode, Warning, "Upgrading '%ls' to '%ls' in '%ls' dropped the connection on input '%ls'. Reconnect it and save the asset.",
					*OldDescName, *NodeData.GetScriptStruct()->GetName(), *GetPathName(), *OldInputName.ToString());
				NumDropped--;
			}
		}
	}

	// The baked NodeDesc on the asset was compiled from the descriptor this node used to hold, so it no
	// longer matches the graph. Set the flag rather than call MarkModifiedForCompile: that can recompile
	// straight away, and a compile during PostLoad would read nodes the loader has not reached yet
	if (UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph())
	{
		Graph->bModifiedSinceCompile = true;
	}
}

void UUAFAnimTreeEdGraphNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() != GET_MEMBER_NAME_CHECKED(UUAFAnimTreeEdGraphNode, NodeData))
	{
		return;
	}

	SanitizeChildNodeEntries();

	// The edit may have changed the referenced asset.
	RefreshParameterBindings();

	MarkGraphModifiedForCompile();
}

bool UUAFAnimTreeEdGraphNode::RefreshParameterBindings(TArray<FName>* OutDroppedBindings)
{
	return RefreshParameterBindingsWith(&UE::UAF::RefreshParameterBindings, OutDroppedBindings);
}

bool UUAFAnimTreeEdGraphNode::RefreshParameterBindingsForCompile(TArray<FName>* OutDroppedBindings)
{
	return RefreshParameterBindingsWith(&UE::UAF::RefreshParameterBindingsForCompile, OutDroppedBindings);
}

bool UUAFAnimTreeEdGraphNode::RefreshParameterBindingsWith(bool (*InRefresh)(UE::UAF::FUAFAnimNodeDesc&, TArray<FName>*), TArray<FName>* OutDroppedBindings)
{
	using UE::UAF::FUAFAnimNodeDesc;

	if (UE::UAF::Cast<UE::UAF::IAnimNodeDescHasParameterBindings>(NodeData.GetPtr<FUAFAnimNodeDesc>()) == nullptr)
	{
		return false;
	}

	// Refresh a copy, because Modify has to run before NodeData changes for undo to restore the dropped bindings.
	TInstancedStruct<FUAFAnimNodeDesc> RefreshedNodeData = NodeData;
	if (!InRefresh(RefreshedNodeData.GetMutable(), OutDroppedBindings))
	{
		return false;
	}

	Modify();
	NodeData = MoveTemp(RefreshedNodeData);
	return true;
}

void UUAFAnimTreeEdGraphNode::PostEditUndo()
{
	Super::PostEditUndo();

	SanitizeChildNodeEntries();

	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyGraphChanged();
	}
}

void UUAFAnimTreeEdGraphNode::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	Super::PostTransacted(TransactionEvent);

	if (TransactionEvent.GetEventType() != ETransactionObjectEventType::UndoRedo)
	{
		return;
	}

	// An undo that only moved the node leaves the compiled tree as it was. Dragging a comment moves the nodes inside it,
	// so without this, undoing a comment drag would ask for a compile. Anything else marks, an unrecognised change
	// included: pins are serialized outside of properties, so a change to links shows as a non-property change.
	const bool bOnlyMoved =
		!TransactionEvent.HasNonPropertyChanges()
		&& !TransactionEvent.HasIdOrPendingKillChanges()
		&& !TransactionEvent.HasOuterChange()
		&& TransactionEvent.HasPropertyChanges()
		&& Algo::AllOf(TransactionEvent.GetChangedProperties(), [](const FName PropertyName)
			{
				return PropertyName == GET_MEMBER_NAME_CHECKED(UEdGraphNode, NodePosX)
					|| PropertyName == GET_MEMBER_NAME_CHECKED(UEdGraphNode, NodePosY);
			});

	if (!bOnlyMoved)
	{
		MarkGraphModifiedForCompile();
	}
}

void UUAFAnimTreeEdGraphNode::AllocateDefaultPins()
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	const FEdGraphPinType PosePinType = UUAFAnimTreeEdGraphSchema::MakePosePinType();

	for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(NodeData.GetScriptStruct()))
	{
		// An InstancedStruct entry can declare a narrower type than any descriptor, and the pin shows that type
		FEdGraphPinType EntryPinType = PosePinType;
		if (Entry.BaseStruct != nullptr)
		{
			EntryPinType.PinSubCategoryObject = const_cast<UScriptStruct*>(Entry.BaseStruct);
		}

		CreatePin(EGPD_Input, EntryPinType, Entry.Name);
	}

	CreatePin(EGPD_Output, PosePinType, PosePinName);
}

void UUAFAnimTreeEdGraphNode::ReconstructNode()
{
	// Drop links to pins their own node has already forgotten about.
	for (UEdGraphPin* Pin : Pins)
	{
		for (int32 LinkIndex = Pin->LinkedTo.Num() - 1; LinkIndex >= 0; --LinkIndex)
		{
			if (!UE::UAF::UncookedOnly::AnimTreeGraph::Private::IsLiveLink(Pin->LinkedTo[LinkIndex]))
			{
				Pin->LinkedTo.RemoveAt(LinkIndex);
			}
		}
	}

	TArray<UEdGraphPin*> OldPins(Pins);
	Pins.Reset();

	AllocateDefaultPins();

	// Match pins by name and direction
	TArray<UEdGraphPin*> UnmatchedOldPins;
	for (UEdGraphPin* OldPin : OldPins)
	{
		UEdGraphPin* NewPin = FindPin(OldPin->PinName, OldPin->Direction);
		if (NewPin != nullptr)
		{
			NewPin->MovePersistentDataFromOldPin(*OldPin);
		}
		else if (OldPin->Direction == EGPD_Input && OldPin->LinkedTo.Num() > 0)
		{
			UnmatchedOldPins.Add(OldPin);
		}
	}

	// A single renamed entry is the common case - a descriptor swapped for another single-child type - so carry the
	// connection across rather than making the user redo it.
	if (UnmatchedOldPins.Num() == 1)
	{
		TArray<UEdGraphPin*> FreeInputPins;
		for (UEdGraphPin* Pin : Pins)
		{
			if (Pin->Direction == EGPD_Input && Pin->LinkedTo.Num() == 0)
			{
				FreeInputPins.Add(Pin);
			}
		}

		if (FreeInputPins.Num() == 1)
		{
			FreeInputPins[0]->MovePersistentDataFromOldPin(*UnmatchedOldPins[0]);
			UnmatchedOldPins.Reset();
		}
	}

	for (const UEdGraphPin* DroppedPin : UnmatchedOldPins)
	{
		AddCompilerMessage(EMessageSeverity::Warning,
			FText::Format(
				LOCTEXT("DroppedChildConnectionFormat", "Input '{0}' no longer exists; its connection was dropped."),
				FText::FromName(DroppedPin->PinName)).ToString());
	}

	for (UEdGraphPin* OldPin : OldPins)
	{
		OldPin->Modify();
		UEdGraphNode::DestroyPin(OldPin);
	}
}

FText UUAFAnimTreeEdGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (const UScriptStruct* DescStruct = NodeData.GetScriptStruct())
	{
		return DescStruct->GetDisplayNameText();
	}

	return LOCTEXT("EmptyNodeTitle", "Anim Node");
}

FText UUAFAnimTreeEdGraphNode::GetTooltipText() const
{
	if (const UScriptStruct* DescStruct = NodeData.GetScriptStruct())
	{
		return DescStruct->GetToolTipText();
	}

	return LOCTEXT("EmptyNodeTooltip", "An anim node with no descriptor type chosen.");
}

FText UUAFAnimTreeEdGraphNode::GetPinDisplayName(const UEdGraphPin* Pin) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	if (Pin == nullptr || Pin->Direction == EGPD_Output)
	{
		return FText::GetEmpty();
	}

	// With a single child there is nothing to disambiguate, so the pin reads better bare.
	const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(NodeData.GetScriptStruct());
	if (Entries.Num() <= 1)
	{
		return FText::GetEmpty();
	}

	if (const FUAFChildNodeEntry* Entry = Private::FindEntryForPin(NodeData.GetScriptStruct(), *Pin))
	{
		return Entry->Property->GetDisplayNameText();
	}

	return FText::FromName(Pin->PinName);
}

bool UUAFAnimTreeEdGraphNode::CanDuplicateNode() const
{
	return true;
}

void UUAFAnimTreeEdGraphNode::PinConnectionListChanged(UEdGraphPin* Pin)
{
	Super::PinConnectionListChanged(Pin);

	MarkGraphModifiedForCompile();
}

void UUAFAnimTreeEdGraphNode::AutowireNewNode(UEdGraphPin* FromPin)
{
	if (FromPin == nullptr)
	{
		return;
	}

	const UEdGraphSchema* Schema = GetSchema();
	if (Schema == nullptr)
	{
		return;
	}

	// Cache what FromPin was already connected to
	UEdGraphPin* DisplacedPin = !FromPin->LinkedTo.IsEmpty() ? FromPin->LinkedTo[0] : nullptr;

	if (FromPin->Direction == EGPD_Output)
	{
		TArray<UEdGraphPin*> InputPins;
		GetInputPins(InputPins);
		if (InputPins.IsEmpty())
		{
			return;
		}

		Schema->TryCreateConnection(FromPin, InputPins[0]);

		// FromPin fed DisplacedPin; now we do.
		if (DisplacedPin != nullptr)
		{
			Schema->TryCreateConnection(GetOutputPin(), DisplacedPin);
		}
	}
	else
	{
		Schema->TryCreateConnection(GetOutputPin(), FromPin);

		// DisplacedPin fed FromPin; now it feeds us instead.
		if (DisplacedPin != nullptr)
		{
			TArray<UEdGraphPin*> InputPins;
			GetInputPins(InputPins);
			if (!InputPins.IsEmpty())
			{
				Schema->TryCreateConnection(DisplacedPin, InputPins[0]);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
