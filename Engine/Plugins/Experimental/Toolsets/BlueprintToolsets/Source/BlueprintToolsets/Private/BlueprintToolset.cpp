// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintToolset.h"

#include "Algo/LevenshteinDistance.h"
#include "Animation/AnimBlueprint.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "BlueprintDslShared.h"
#include "BlueprintEditorLibrary/BlueprintGraphEditor.h"
#include "BlueprintEditorLibrary/BlueprintGraphPin.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintProbeScope.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "Components/ActorComponent.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Factories/BlueprintInterfaceFactory.h"
#include "Factories/BlueprintMacroFactory.h"
#include "GameFramework/Actor.h"
#include "GraphDiffControl.h"
#include "GraphDsl/DslNames.h"
#include "IAssetTools.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_EditablePinBase.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Variable.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/KismetNameValidators.h"
#include "LayeredBlueprintLayoutLibrary.h"
#include "LayeredGraphLayout.h"
#include "Logging/TokenizedMessage.h"
#include "Math/UnitConversion.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SubobjectData.h"
#include "SubobjectDataBlueprintFunctionLibrary.h"
#include "SubobjectDataHandle.h"
#include "SubobjectDataSubsystem.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "ToolsetRegistry/ToolsetPermissionProvider.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "BlueprintToolset"

namespace
{
	// Variable metadata keys the editor's details panel writes that FBlueprintMetadata has no constant for.
	static_assert(static_cast<uint8>(EBlueprintReplicationCondition::SkipReplay) == COND_SkipReplay,
		"EBlueprintReplicationCondition mirrors ELifetimeCondition by value");

	namespace VariableFlagKeys
	{
		const FName SliderMin(TEXT("UIMin"));
		const FName SliderMax(TEXT("UIMax"));
		const FName ValueMin(TEXT("ClampMin"));
		const FName ValueMax(TEXT("ClampMax"));
		const FName Units(TEXT("ForceUnits"));
		const FName MultiLine(TEXT("MultiLine"));
	}

	// The details panel stores a unit as its full name, such as "Centimeters"; an abbreviation such as "cm" names it too.
	TOptional<FString> UnitName(const FString& Unit)
	{
		const TOptional<EUnit> Parsed = FUnitConversion::UnitFromString(*Unit);
		const TConstArrayView<const TCHAR*> Names = FUnitConversion::GetSupportedUnits();
		if (!Parsed.IsSet() || !Names.IsValidIndex(static_cast<int32>(Parsed.GetValue())))
		{
			return {};
		}
		return FString(Names[static_cast<int32>(Parsed.GetValue())]);
	}

	// Palette type-id prefixes of fixed-role nodes. GetNodeTypePins takes a node reference, not a palette type id;
	// CreateNodeRefusal recognizes these prefixes to name the tool or reference to use instead.
	const FString EventPrefix = TEXT("AddEvent|");
	const FString CustomEventPrefix = EventPrefix + TEXT("Custom|");
	const FString ParentCallNode = TEXT("|CallParentFunction");
	const FString VariablePrefix = TEXT("Variables|");
	const FString DispatcherPrefix = TEXT("Default|EventDispatcher");

	/** A pin's type id, the same in every editor language. The schema's type text is read from its
	 *  source, but it copies a class or struct name in as a plain string, so that name's translation
	 *  survives ("Actor Object Reference" reads with Actor translated); swap each one for its source. */
	FString PinTypeId(const FBlueprintGraphPin& Pin)
	{
		FString Id = UBlueprintGraphPinLibrary::GetPinTypeDisplayString(Pin).BuildSourceString();
		const FEdGraphPinType Type = UBlueprintGraphPinLibrary::GetPinType(Pin);
		const TArray<const UObject*> Named = { Type.PinSubCategoryObject.Get(), Type.PinValueType.TerminalSubCategoryObject.Get() };
		for (const UObject* Object : Named)
		{
			if (const UField* Field = Cast<UField>(Object))
			{
				const FText Name = Field->GetDisplayNameText();
				const FString Localized = FName::NameToDisplayString(Name.ToString(), /*bIsBool*/ false);
				const FString Source = FName::NameToDisplayString(Name.BuildSourceString(), /*bIsBool*/ false);
				if (!Localized.Equals(Source, ESearchCase::CaseSensitive))
				{
					Id.ReplaceInline(*Localized, *Source, ESearchCase::CaseSensitive);
				}
			}
		}
		return Id;
	}

	FString ScopeName(EBlueprintVariableScope Scope)
	{
		switch (Scope)
		{
		case EBlueprintVariableScope::Member: return TEXT("member");
		case EBlueprintVariableScope::Local: return TEXT("local");
		case EBlueprintVariableScope::Component: return TEXT("component");
		default: return TEXT("");
		}
	}

	FString NodeTitleString(UEdGraphNode* Node)
	{
		// Uses the single-line ListView title, not the multi-line FullTitle (Name + subtitle,
		// e.g. a custom event's "Custom Event" line).
		return Node ? Node->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString(TEXT("?"));
	}

	// Where a new node nothing feeds goes, as the DSL places one: in a fresh band below the graph's nodes, clear of every one.
	FIntPoint NewEntryPosition(const UEdGraph& Graph)
	{
		TArray<FIntPoint> Occupied;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node)
			{
				Occupied.Emplace(Node->NodePosX, Node->NodePosY);
			}
		}
		return UE::EditorToolset::LayeredLayout::PlaceCreatedNode(TOptional<FIntPoint>(), /*AnchorWidth*/ 0, Occupied);
	}

	// The library's messages name its own functions; agents reach those through the toolset's tools and the DSL. Nodes
	// are created by DSL statements. AddTimeline declares timelines; no tool declares add-component nodes, so their
	// refusals name the script function that does.
	FString ToolsetSpelling(const FString& LibraryMessage)
	{
		FString Message = LibraryMessage;
		Message.ReplaceInline(*(GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString() + TEXT("(")),
			*(GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, AddEvent).ToString() + TEXT("(")), ESearchCase::CaseSensitive);
		const FString CreateNodeName = GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateNodeFromReference).ToString();
		const TCHAR* DslWriters = TEXT("BlueprintDslToolset's Write or Edit");
		// CreateNodeFromReference("Body") becomes the statement that creates Body.
		const FString CallOpen = CreateNodeName + TEXT("(\"");
		int32 CallStart = Message.Find(CallOpen, ESearchCase::CaseSensitive);
		while (CallStart != INDEX_NONE)
		{
			const int32 BodyStart = CallStart + CallOpen.Len();
			const int32 BodyEnd = Message.Find(TEXT("\")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, BodyStart);
			if (BodyEnd == INDEX_NONE)
			{
				break;
			}
			const FString Statement = FString::Printf(TEXT("a DSL statement (`%s` ...) through %s"), *Message.Mid(BodyStart, BodyEnd - BodyStart), DslWriters);
			Message = Message.Left(CallStart) + Statement + Message.Mid(BodyEnd + 2);
			CallStart = Message.Find(CallOpen, ESearchCase::CaseSensitive, ESearchDir::FromStart, CallStart + Statement.Len());
		}
		Message.ReplaceInline(*CreateNodeName, *FString::Printf(TEXT("a DSL statement through %s"), DslWriters), ESearchCase::CaseSensitive);
		struct FDeclaration
		{
			FName LibraryFunction;
			// The tool that creates the declaration, or NAME_None when only a script function does.
			FName ToolFunction;
			const TCHAR* PythonFunction;
			const TCHAR* What;
		};
		const FDeclaration Declarations[] = {
			{ GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddTimeline), GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, AddTimeline), TEXT("add_timeline"), TEXT("a timeline") },
			{ GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddComponentNode), NAME_None, TEXT("add_component_node"), TEXT("an add-component node") },
		};
		for (const FDeclaration& Declaration : Declarations)
		{
			const FString LibraryTail = FString::Printf(TEXT("is a declaration; create it with %s."), *Declaration.LibraryFunction.ToString());
			if (Message.EndsWith(LibraryTail, ESearchCase::CaseSensitive))
			{
				Message.LeftChopInline(LibraryTail.Len());
				Message += Declaration.ToolFunction.IsNone()
					? FString::Printf(TEXT("is a declaration, which no DSL statement creates; from Python, unreal.BlueprintEditorLibrary.%s creates %s."),
						Declaration.PythonFunction, Declaration.What)
					: FString::Printf(TEXT("is a declaration, which no DSL statement creates; %s creates %s."),
						*Declaration.ToolFunction.ToString(), Declaration.What);
			}
		}
		return Message;
	}

	/**
	 * Returns why a Blueprint variable cannot hold Type, a class, struct or enum, or an empty string when it can. TypeName,
	 * when set, is the type text that named it.
	 */
	FString BlueprintTypeRefusal(const UObject* Type, const FString& TypeName)
	{
		const UClass* Class = Cast<UClass>(Type);
		const UScriptStruct* Struct = Cast<UScriptStruct>(Type);
		const UEnum* Enum = Cast<UEnum>(Type);
		const bool bAllowed = Class ? UEdGraphSchema_K2::IsAllowableBlueprintVariableType(Class)
			: Struct ? UEdGraphSchema_K2::IsAllowableBlueprintVariableType(Struct)
			: Enum ? UEdGraphSchema_K2::IsAllowableBlueprintVariableType(Enum)
			: true;
		if (bAllowed)
		{
			return FString();
		}
		const FString Named = TypeName.IsEmpty() ? FString() : FString::Printf(TEXT("Type \"%s\" names "), *TypeName);
		return FString::Printf(TEXT("%s%s, which is not a Blueprint type (it is not marked BlueprintType), so no variable or param can hold it."),
			*Named, *UE::BlueprintReferences::GetTypeReference(*Type));
	}

	/**
	 * Raises and returns false when Type is a class, struct or enum that a Blueprint variable cannot hold. TypeName, when set,
	 * is the type text that named it.
	 */
	bool CheckBlueprintType(const UObject* Type, const FString& TypeName = FString())
	{
		const FString Refusal = BlueprintTypeRefusal(Type, TypeName);
		if (!Refusal.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(Refusal);
		}
		return Refusal.IsEmpty();
	}

	/** Returns why PinType, a set or map, can't hold its element or key, or an empty string when it can. TypeText names the type. */
	FString ContainerHashRefusal(const FEdGraphPinType& PinType, const FString& TypeText)
	{
		// A set's element and a map's key are hashed; the compiler refuses a container whose type can't be.
		if (!(PinType.IsSet() || PinType.IsMap()) || FBlueprintEditorUtils::HasGetTypeHash(PinType))
		{
			return FString();
		}
		FEdGraphPinType Hashed = PinType;
		Hashed.ContainerType = EPinContainerType::None;
		Hashed.PinValueType = FEdGraphTerminalType();
		const TCHAR* HashedRole = PinType.IsSet() ? TEXT("set element") : TEXT("map key");
		return FString::Printf(TEXT(
			"Type \"%s\" needs %s to be hashed as a %s, and it can't be. Use an Array, or a %s type that can be hashed, such as Name, String or Integer."),
			*TypeText, *UBlueprintEditorLibrary::PinTypeToText(Hashed), HashedRole, HashedRole);
	}

	/** Raises and returns false when Name is too long for an FName, which is fatal to build. What names the argument. */
	bool CheckNameFits(const FString& Name, const TCHAR* What)
	{
		FString TooLong;
		if (UE::BlueprintReferences::CheckNameLength(Name, TooLong))
		{
			return true;
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s %s Pass a shorter %s."), What, *TooLong, What));
		return false;
	}
}

// -------------------------------------------------------------------------
// FPreservePackageDirty
// -------------------------------------------------------------------------

UBlueprintToolset::FPreservePackageDirty::FPreservePackageDirty(UBlueprint* InBlueprint)
	: Blueprint(InBlueprint)
{
	if (Blueprint)
	{
		if (UPackage* Package = Blueprint->GetOutermost())
		{
			bWasDirty = Package->IsDirty();
		}
	}
}

UBlueprintToolset::FPreservePackageDirty::~FPreservePackageDirty()
{
	if (Blueprint)
	{
		if (UPackage* Package = Blueprint->GetOutermost())
		{
			Package->SetDirtyFlag(bWasDirty);
		}
	}
}

// -------------------------------------------------------------------------
// Pin helpers
// -------------------------------------------------------------------------

TArray<FBlueprintGraphPin> UBlueprintToolset::ListPins(UEdGraphNode* Node, EEdGraphPinDirection Direction)
{
	const UK2Node* K2Node = Cast<UK2Node>(Node);
	if (!K2Node)
	{
		return {};
	}
	return UBlueprintEditorLibrary::ListAllPins(K2Node, Direction);
}

FBlueprintGraphPin UBlueprintToolset::ResolvePin(const FBlueprintPinID& PinId)
{
	TArray<FBlueprintGraphPin> Pins = ListPins(PinId.Node, PinId.Direction);
	if (PinId.IndexId < 0 || PinId.IndexId >= Pins.Num())
	{
		const TCHAR* Tag = PinId.Direction == EGPD_Output ? TEXT("output") : TEXT("input");
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("No %s pin at index %d on node \"%s\"; it has %d %s pin(s). Pins on this node: %s"),
			Tag, PinId.IndexId, *NodeTitleString(PinId.Node), Pins.Num(), Tag, *DescribeNodePins(PinId.Node, &PinId)));
		return FBlueprintGraphPin();
	}
	return Pins[PinId.IndexId];
}

FBlueprintPinID UBlueprintToolset::PinToId(const FBlueprintGraphPin& Pin)
{
	FBlueprintPinID Id;
	UK2Node* OwningNode = UBlueprintGraphPinLibrary::GetOwningNode(Pin);
	Id.Node = OwningNode;
	Id.Direction = UBlueprintGraphPinLibrary::GetPinDirection(Pin);
	const FName PinName = UBlueprintGraphPinLibrary::GetPinName(Pin);
	TArray<FBlueprintGraphPin> Siblings = ListPins(OwningNode, Id.Direction);
	Id.IndexId = 0;
	for (int32 Index = 0; Index < Siblings.Num(); ++Index)
	{
		if (UBlueprintGraphPinLibrary::GetPinName(Siblings[Index]) == PinName)
		{
			Id.IndexId = Index;
			break;
		}
	}
	return Id;
}

FString UBlueprintToolset::PinLabel(const FBlueprintGraphPin& Pin, const FBlueprintPinID& PinId)
{
	const TCHAR* Tag = PinId.Direction == EGPD_Output ? TEXT("output") : TEXT("input");
	return FString::Printf(TEXT("%s[%d] %s (%s)"), Tag, PinId.IndexId,
		*UBlueprintGraphPinLibrary::GetPinName(Pin).ToString(),
		*PinTypeId(Pin));
}

FString UBlueprintToolset::DescribeNodePins(UEdGraphNode* Node, const FBlueprintPinID* Target)
{
	TArray<FBlueprintGraphPin> Pins;
	if (Target)
	{
		Pins = ListPins(Node, Target->Direction);
	}
	else
	{
		Pins = ListPins(Node, EGPD_Input);
		Pins.Append(ListPins(Node, EGPD_Output));
	}
	TArray<FBlueprintPinID> Ids;
	Ids.Reserve(Pins.Num());
	for (const FBlueprintGraphPin& P : Pins)
	{
		Ids.Add(PinToId(P));
	}
	if (Target)
	{
		TArray<int32> Order;
		for (int32 I = 0; I < Pins.Num(); ++I) { Order.Add(I); }
		Order.Sort([&Ids, Target](int32 A, int32 B)
		{
			return FMath::Abs(Ids[A].IndexId - Target->IndexId) < FMath::Abs(Ids[B].IndexId - Target->IndexId);
		});
		TArray<FString> Rendered;
		for (int32 I : Order) { Rendered.Add(PinLabel(Pins[I], Ids[I])); }
		return SummarizeOptions(Rendered, TEXT("call GetNodeInfos on the node to inspect its pins"));
	}
	TArray<FString> Rendered;
	for (int32 I = 0; I < Pins.Num(); ++I) { Rendered.Add(PinLabel(Pins[I], Ids[I])); }
	return SummarizeOptions(Rendered, TEXT("call GetNodeInfos on the node to inspect its pins"));
}

FString UBlueprintToolset::DescribeNodeConnections(UEdGraphNode* Node, const FBlueprintPinID* Target)
{
	TArray<FBlueprintGraphPin> Pins;
	if (Target)
	{
		Pins = ListPins(Node, Target->Direction);
	}
	else
	{
		Pins = ListPins(Node, EGPD_Input);
		Pins.Append(ListPins(Node, EGPD_Output));
	}

	struct FConn
	{
		FBlueprintGraphPin Pin;
		FBlueprintGraphPin Other;
		int32 SourceIndex;
	};
	TArray<FConn> Conns;
	for (int32 I = 0; I < Pins.Num(); ++I)
	{
		for (const FBlueprintGraphPin& Other : UBlueprintGraphPinLibrary::ListConnectedPins(Pins[I]))
		{
			Conns.Add({Pins[I], Other, I});
		}
	}
	if (Target)
	{
		TArray<FBlueprintPinID> Ids;
		for (const FConn& C : Conns) { Ids.Add(PinToId(C.Pin)); }
		TArray<int32> Order;
		for (int32 I = 0; I < Conns.Num(); ++I) { Order.Add(I); }
		Order.Sort([&Ids, Target](int32 A, int32 B)
		{
			return FMath::Abs(Ids[A].IndexId - Target->IndexId) < FMath::Abs(Ids[B].IndexId - Target->IndexId);
		});
		TArray<FString> Rendered;
		for (int32 I : Order)
		{
			const FConn& C = Conns[I];
			const FString ThisLabel = PinLabel(C.Pin, PinToId(C.Pin));
			const FString OtherLabel = FString::Printf(TEXT("\"%s\".%s"),
				*NodeTitleString(UBlueprintGraphPinLibrary::GetOwningNode(C.Other)), *PinLabel(C.Other, PinToId(C.Other)));
			Rendered.Add(UBlueprintGraphPinLibrary::GetPinDirection(C.Pin) == EGPD_Output
				? FString::Printf(TEXT("%s -> %s"), *ThisLabel, *OtherLabel)
				: FString::Printf(TEXT("%s -> %s"), *OtherLabel, *ThisLabel));
		}
		return SummarizeOptions(Rendered, TEXT("call GetNodeInfos on the node to inspect its connections"));
	}
	TArray<FString> Rendered;
	for (const FConn& C : Conns)
	{
		const FString ThisLabel = PinLabel(C.Pin, PinToId(C.Pin));
		const FString OtherLabel = FString::Printf(TEXT("\"%s\".%s"),
			*NodeTitleString(UBlueprintGraphPinLibrary::GetOwningNode(C.Other)), *PinLabel(C.Other, PinToId(C.Other)));
		Rendered.Add(UBlueprintGraphPinLibrary::GetPinDirection(C.Pin) == EGPD_Output
			? FString::Printf(TEXT("%s -> %s"), *ThisLabel, *OtherLabel)
			: FString::Printf(TEXT("%s -> %s"), *OtherLabel, *ThisLabel));
	}
	return SummarizeOptions(Rendered, TEXT("call GetNodeInfos on the node to inspect its connections"));
}

// -------------------------------------------------------------------------
// Node info
// -------------------------------------------------------------------------

FBlueprintNodeInfo UBlueprintToolset::GetNodeInfo(UEdGraphNode* Node)
{
	FBlueprintNodeInfo Info;
	if (!Node)
	{
		return Info;
	}
	Info.Reference = UBlueprintEditorLibrary::GetNodeReference(Node);
	Info.AnchorName = UBlueprintEditorLibrary::GetNodeAnchorName(Node);
	Info.Description = Node->GetTooltipText().ToString();
	Info.Node = Node;
	Info.Position = UBlueprintEditorLibrary::GetNodePos(Node);
	for (int32 DirIdx = 0; DirIdx < 2; ++DirIdx)
	{
		const EEdGraphPinDirection Dir = DirIdx == 0 ? EGPD_Input : EGPD_Output;
		TArray<FBlueprintPinInfo>& Bucket = DirIdx == 0 ? Info.InputPins : Info.OutputPins;
		for (const FBlueprintGraphPin& Pin : ListPins(Node, Dir))
		{
			FBlueprintPinInfo PinInfo;
			PinInfo.Name = UBlueprintGraphPinLibrary::GetPinName(Pin).ToString();
			PinInfo.TypeId = PinTypeId(Pin);
			PinInfo.PinId = PinToId(Pin);
			for (const FBlueprintGraphPin& Connected : UBlueprintGraphPinLibrary::ListConnectedPins(Pin))
			{
				PinInfo.ConnectedPins.Add(PinToId(Connected));
			}
			PinInfo.Value = UBlueprintGraphPinLibrary::GetPinValue(Pin);
			Bucket.Add(MoveTemp(PinInfo));
		}
	}
	return Info;
}

TArray<FBlueprintNodeInfo> UBlueprintToolset::GetNodeInfos(const TArray<UEdGraphNode*>& Nodes)
{
	TArray<FBlueprintNodeInfo> Result;
	Result.Reserve(Nodes.Num());
	for (UEdGraphNode* Node : Nodes)
	{
		Result.Add(GetNodeInfo(Node));
	}
	return Result;
}

bool UBlueprintToolset::RejectCommentBox(UEdGraphNode* Node, const FString& Verb, const FString& Instead)
{
	UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
	if (!Comment)
	{
		return true;
	}
	const FString Label = UBlueprintEditorLibrary::GetCommentText(Comment);
	FString Reason;
	if (!Instead.IsEmpty())
	{
		Reason = FString::Printf(TEXT("A node note and a comment box label are the same field, so this would target the label. Call %s instead."), *Instead);
	}
	else
	{
		Reason = TEXT("A comment box has no note bubble.");
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s does not apply to the comment box \"%s\". %s"), *Verb, *Label, *Reason));
	return false;
}

UBlueprint* UBlueprintToolset::BlueprintForNode(UEdGraphNode* Node)
{
	UObject* Outer = Node ? Node->GetOuter() : nullptr;
	while (Outer)
	{
		if (UBlueprint* Bp = Cast<UBlueprint>(Outer))
		{
			return Bp;
		}
		Outer = Outer->GetOuter();
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("\"%s\" is not in a Blueprint graph."), *NodeTitleString(Node)));
	return nullptr;
}

bool UBlueprintToolset::IsDispatcherGraph(UEdGraph* Graph)
{
	UBlueprint* Blueprint = Graph ? Cast<UBlueprint>(Graph->GetOuter()) : nullptr;
	if (!Blueprint)
	{
		return false;
	}
	for (const FName& Name : UBlueprintEditorLibrary::ListEventDispatchers(Blueprint))
	{
		if (Name == FName(*Graph->GetName()))
		{
			return true;
		}
	}
	return false;
}

bool UBlueprintToolset::IsFunctionGraph(UEdGraph* Graph)
{
	if (!Graph || IsDispatcherGraph(Graph))
	{
		return false;
	}
	return FindNodes(Graph, FString(), UK2Node_FunctionEntry::StaticClass()).Num() == 1;
}

UBlueprintGraphEditor* UBlueprintToolset::FunctionGraphEditor(UEdGraph* Graph)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return nullptr;
	}
	if (IsDispatcherGraph(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("\"%s\" is an event dispatcher, not a function graph."), *Graph->GetName()));
		return nullptr;
	}
	if (!IsFunctionGraph(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("\"%s\" is not a function graph."), *Graph->GetName()));
		return nullptr;
	}
	return UBlueprintGraphEditor::GetGraphEditor(Graph);
}

// -------------------------------------------------------------------------
// SummarizeOptions / closest-match sorting
// -------------------------------------------------------------------------

void UBlueprintToolset::SortStringsClosestTo(TArray<FString>& Items, const FString& Target)
{
	Items.Sort([&Target](const FString& A, const FString& B)
	{
		return Algo::LevenshteinDistance(Target, A) < Algo::LevenshteinDistance(Target, B);
	});
}

FString UBlueprintToolset::SummarizeOptions(const TArray<FString>& Items, const FString& HowToList, int32 Threshold, int32 Show)
{
	if (Items.IsEmpty())
	{
		return TEXT("(none)");
	}
	if (Items.Num() <= Threshold)
	{
		return FString::Join(Items, TEXT(", "));
	}
	TArray<FString> Shown(Items.GetData(), FMath::Min(Show, Items.Num()));
	return FString::Printf(TEXT("%s (+%d more; %s)"), *FString::Join(Shown, TEXT(", ")), Items.Num() - Shown.Num(), *HowToList);
}

// -------------------------------------------------------------------------
// Blueprint creation, compilation, and graph listing
// -------------------------------------------------------------------------

bool UBlueprintToolset::RequirePaletteGraph(UEdGraph* Graph)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return false;
	}
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	if (Blueprint && !Blueprint->GeneratedClass)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s has no generated class, so graph %s has no node palette. Compile the Blueprint with %s first."),
			*Blueprint->GetName(), *Graph->GetName(), *GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, CompileBlueprint).ToString()));
		return false;
	}
	return true;
}

namespace UE::BlueprintToolsets::Private
{
	// Validates FolderPath and checks that no asset named AssetName exists there. Returns the sanitized package path, or
	// an empty string after raising an error.
	static FString ValidateNewAssetPath(const FString& FolderPath, const FString& AssetName)
	{
		if (!UToolsetLibrary::ValidateAssetPath(FolderPath))
		{
			return FString();
		}
		// Sanitized to match the package path CreateBlueprintAssetWithParent actually creates (it
		// sanitizes AssetPath itself, e.g. turning a space into '_'), so this check can't be bypassed by
		// an unsanitized name that collides with an already-sanitized asset.
		const FString AssetPath = UPackageTools::SanitizePackageName(FolderPath / AssetName);
		const FString SanitizedAssetName = FPackageName::GetShortName(AssetPath);
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *AssetPath, *SanitizedAssetName);
		// DoesPackageExist alone only catches an already-saved asset; a same-session, not-yet-saved
		// duplicate (the common case in a test, and for an agent creating several assets in a row)
		// is only visible as an in-memory object under that exact path.
		if (FPackageName::DoesPackageExist(AssetPath) || FindObject<UObject>(nullptr, *ObjectPath))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("create: %s at %s already exists"), *SanitizedAssetName, *FolderPath));
			return FString();
		}
		return AssetPath;
	}

	// Creates a Blueprint asset at AssetPath through one of the editor's Blueprint factories.
	static UBlueprint* CreateBlueprintWithFactory(const FString& AssetPath, UFactory& Factory)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		return Cast<UBlueprint>(AssetTools.CreateAsset(
			FPackageName::GetShortName(AssetPath), FPackageName::GetLongPackagePath(AssetPath), UBlueprint::StaticClass(), &Factory));
	}
}

UBlueprint* UBlueprintToolset::Create(const FString& FolderPath, const FString& AssetName, UClass* AssetType)
{
	using namespace UE::BlueprintToolsets::Private;
	if (!AssetType || !AssetType->IsChildOf(UObject::StaticClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s cannot be stored in a Blueprint."), AssetType ? *AssetType->GetName() : TEXT("null")));
		return nullptr;
	}
	const bool bIsBlueprintInterface = AssetType == UInterface::StaticClass();
	if (!bIsBlueprintInterface && AssetType->HasAnyClassFlags(CLASS_Interface))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is an interface class, which cannot be a Blueprint's parent. Pass Interface as AssetType to create a Blueprint Interface, or create a Blueprint and call AddInterface to implement %s."),
			*AssetType->GetName(), *AssetType->GetName()));
		return nullptr;
	}
	const FString AssetPath = ValidateNewAssetPath(FolderPath, AssetName);
	if (AssetPath.IsEmpty())
	{
		return nullptr;
	}
	UBlueprint* Blueprint = bIsBlueprintInterface
		? CreateBlueprintWithFactory(AssetPath, *NewObject<UBlueprintInterfaceFactory>())
		: UBlueprintEditorLibrary::CreateBlueprintAssetWithParent(AssetPath, AssetType);
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not create Blueprint %s."), *AssetName));
		return nullptr;
	}
	return Blueprint;
}

UBlueprint* UBlueprintToolset::CreateMacroLibrary(const FString& FolderPath, const FString& AssetName, UClass* ParentClass)
{
	using namespace UE::BlueprintToolsets::Private;
	if (!ParentClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ParentClass must not be null. Pass the class whose Blueprints will use the macros, for example Actor."));
		return nullptr;
	}
	if (ParentClass->HasAnyClassFlags(CLASS_Interface) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(ParentClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s cannot be the parent class of a Macro Library: it must be a Blueprintable class that is not an interface."),
			*ParentClass->GetName()));
		return nullptr;
	}
	const FString AssetPath = ValidateNewAssetPath(FolderPath, AssetName);
	if (AssetPath.IsEmpty())
	{
		return nullptr;
	}
	UBlueprintMacroFactory* Factory = NewObject<UBlueprintMacroFactory>();
	Factory->ParentClass = ParentClass;
	UBlueprint* Blueprint = CreateBlueprintWithFactory(AssetPath, *Factory);
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not create Macro Library %s."), *AssetName));
		return nullptr;
	}
	return Blueprint;
}

TArray<FString> UBlueprintToolset::CompileBlueprint(UBlueprint* Blueprint, bool bWarningsAsErrors)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	FCompilerResultsLog Results;
	UBlueprintEditorLibrary::CompileBlueprintWithResults(Blueprint, Results);
	// The skeleton and full passes report many messages twice, so each line is kept once.
	TArray<FString> Errors;
	TArray<FString> Warnings;
	for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
	{
		const EMessageSeverity::Type Severity = Message->GetSeverity();
		if (Severity != EMessageSeverity::Error && Severity != EMessageSeverity::Warning)
		{
			continue;
		}
		// ToText spells the severity word when the message has no leading severity token, so the text is built from the other tokens; stripping
		// the word from ToText's result would also cut a message whose first word merely starts with it ("ErrorHandler ...").
		FString Text;
		const TArray<TSharedRef<IMessageToken>>& Tokens = Message->GetMessageTokens();
		for (int32 Index = 0; Index < Tokens.Num(); ++Index)
		{
			if (Index == 0 && Tokens[Index]->GetType() == EMessageToken::Severity)
			{
				continue;
			}
			Text += TEXT(" ") + Tokens[Index]->ToText().ToString();
		}
		TArray<FString> Words;
		Text.ParseIntoArrayWS(Words);
		const FString Line = FString::Join(Words, TEXT(" "));
		if (!Line.IsEmpty())
		{
			(Severity == EMessageSeverity::Error ? Errors : Warnings).AddUnique(Line);
		}
	}
	if (Errors.IsEmpty() && Blueprint->Status == BS_Error)
	{
		for (UEdGraph* Graph : UBlueprintEditorLibrary::ListGraphs(Blueprint))
		{
			if (UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph))
			{
				TArray<UK2Node*> ErrorNodes;
				Editor->ListNodesWithErrors(ErrorNodes);
				for (const UK2Node* Node : ErrorNodes)
				{
					Errors.AddUnique(Node->ErrorMsg);
				}
			}
		}
	}
	TArray<FString> Messages;
	Messages.Reserve(Errors.Num() + Warnings.Num());
	for (const FString& Error : Errors)
	{
		Messages.Add(TEXT("Error: ") + Error);
	}
	for (const FString& Warning : Warnings)
	{
		Messages.Add(TEXT("Warning: ") + Warning);
	}
	if (Blueprint->Status == BS_Error)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s failed to compile. Compile Errors: %s"),
			*Blueprint->GetName(), *FString::Join(Messages, TEXT("; "))));
	}
	else if (bWarningsAsErrors && (!Warnings.IsEmpty() || Blueprint->Status == BS_UpToDateWithWarnings))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s compiled with warnings, which bWarningsAsErrors treats as errors. Compile Warnings: %s"),
			*Blueprint->GetName(), *FString::Join(Messages, TEXT("; "))));
	}
	return Messages;
}

UObject* UBlueprintToolset::GetDefaultObject(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	return Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
}

UBlueprint* UBlueprintToolset::CreateFromActor(const FString& FolderPath, const FString& AssetName, AActor* Actor, bool bReplaceActor)
{
	using namespace UE::BlueprintToolsets::Private;
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return nullptr;
	}
	if (Actor->IsTemplate() || !Actor->GetLevel())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is not placed in a level. Pass an actor from a level; to edit a Blueprint's class defaults use GetDefaultObject."),
			*Actor->GetName()));
		return nullptr;
	}
	if (!FKismetEditorUtilities::CanCreateBlueprintOfClass(Actor->GetClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s's class %s cannot be the parent class of a Blueprint."),
			*Actor->GetActorLabel(), *Actor->GetClass()->GetName()));
		return nullptr;
	}
	const FString AssetPath = ValidateNewAssetPath(FolderPath, AssetName);
	if (AssetPath.IsEmpty())
	{
		return nullptr;
	}
	FKismetEditorUtilities::FCreateBlueprintFromActorParams Params;
	Params.bReplaceActor = bReplaceActor;
	Params.bOpenBlueprint = false;
	// The replacement actor is spawned in the world's current level, so the actor's own level is current while it is.
	UWorld* World = Actor->GetWorld();
	ULevel* CurrentLevel = World->GetCurrentLevel();
	if (bReplaceActor)
	{
		World->SetCurrentLevel(Actor->GetLevel());
	}
	ON_SCOPE_EXIT
	{
		World->SetCurrentLevel(CurrentLevel);
	};
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprintFromActor(AssetPath, Actor, Params);
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not create Blueprint %s from %s."), *AssetName, *Actor->GetActorLabel()));
		return nullptr;
	}
	return Blueprint;
}

int32 UBlueprintToolset::ApplyInstanceChanges(AActor* Actor)
{
	if (!Actor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Actor must not be null."));
		return 0;
	}
	if (Actor->IsTemplate() || !Actor->GetLevel())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is not placed in a level. Pass an instance placed in a level; to edit class defaults directly use GetDefaultObject."),
			*Actor->GetName()));
		return 0;
	}
	const UBlueprint* Blueprint = Cast<UBlueprint>(Actor->GetClass()->ClassGeneratedBy);
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is not an instance of a Blueprint class: its class %s is native. Use CreateFromActor to make a Blueprint from it."),
			*Actor->GetActorLabel(), *Actor->GetClass()->GetName()));
		return 0;
	}
	// Records its own undo transaction.
	return FKismetEditorUtilities::ApplyInstanceChangesToBlueprint(Actor);
}

FBlueprintClassSettings UBlueprintToolset::GetClassSettings(UBlueprint* Blueprint)
{
	FBlueprintClassSettings Settings;
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return Settings;
	}
	Settings.DisplayName = Blueprint->BlueprintDisplayName;
	Settings.Description = Blueprint->BlueprintDescription;
	Settings.Category = Blueprint->BlueprintCategory;
	Settings.Namespace = Blueprint->BlueprintNamespace;
	Settings.HideCategories = Blueprint->HideCategories;
	TArray<FString> Imported = Blueprint->ImportedNamespaces.Array();
	Imported.Sort();
	Settings.ImportedNamespaces = MoveTemp(Imported);
	Settings.bAbstract = Blueprint->bGenerateAbstractClass != 0;
	Settings.bDeprecated = Blueprint->bDeprecate != 0;
	switch (Blueprint->CompileMode)
	{
	case EBlueprintCompileMode::Default: Settings.CompileMode = EBlueprintClassCompileMode::Default; break;
	case EBlueprintCompileMode::Development: Settings.CompileMode = EBlueprintClassCompileMode::Development; break;
	case EBlueprintCompileMode::FinalRelease: Settings.CompileMode = EBlueprintClassCompileMode::FinalRelease; break;
	}
	return Settings;
}

void UBlueprintToolset::SetClassSettings(UBlueprint* Blueprint, const FBlueprintClassSettings& Settings)
{
	const FScopedTransaction Transaction(LOCTEXT("SetClassSettings", "Set Class Settings"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	Blueprint->Modify();
	if (Settings.DisplayName.IsSet()) { Blueprint->BlueprintDisplayName = Settings.DisplayName.GetValue(); }
	if (Settings.Description.IsSet()) { Blueprint->BlueprintDescription = Settings.Description.GetValue(); }
	if (Settings.Category.IsSet()) { Blueprint->BlueprintCategory = Settings.Category.GetValue(); }
	if (Settings.Namespace.IsSet()) { Blueprint->BlueprintNamespace = Settings.Namespace.GetValue(); }
	if (Settings.HideCategories.IsSet()) { Blueprint->HideCategories = Settings.HideCategories.GetValue(); }
	if (Settings.ImportedNamespaces.IsSet()) { Blueprint->ImportedNamespaces = TSet<FString>(Settings.ImportedNamespaces.GetValue()); }
	if (Settings.bAbstract.IsSet()) { Blueprint->bGenerateAbstractClass = Settings.bAbstract.GetValue(); }
	if (Settings.bDeprecated.IsSet()) { Blueprint->bDeprecate = Settings.bDeprecated.GetValue(); }
	if (Settings.CompileMode.IsSet())
	{
		switch (Settings.CompileMode.GetValue())
		{
		case EBlueprintClassCompileMode::Default: Blueprint->CompileMode = EBlueprintCompileMode::Default; break;
		case EBlueprintClassCompileMode::Development: Blueprint->CompileMode = EBlueprintCompileMode::Development; break;
		case EBlueprintClassCompileMode::FinalRelease: Blueprint->CompileMode = EBlueprintCompileMode::FinalRelease; break;
		}
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

TArray<UEdGraph*> UBlueprintToolset::ListGraphs(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	return UBlueprintEditorLibrary::ListGraphs(Blueprint);
}

UEdGraph* UBlueprintToolset::GetGraph(UBlueprint* Blueprint, const FString& GraphName)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	TArray<FString> Available;
	for (UEdGraph* Graph : ListGraphs(Blueprint)) { Available.Add(Graph->GetName()); }
	Available.Sort();
	if (!Available.Contains(GraphName))
	{
		TArray<FString> Suggestions = Available;
		SortStringsClosestTo(Suggestions, GraphName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot find graph \"%s\" in \"%s\". Available graphs: %s"),
			*GraphName, *Blueprint->GetName(), *SummarizeOptions(Suggestions, TEXT("call ListGraphs"))));
		return nullptr;
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditorByName(Blueprint, FName(*GraphName));
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Graph \"%s\" exists but could not be opened."), *GraphName));
		return nullptr;
	}
	return Editor->GetGraph();
}

namespace
{
	TOptional<EBlueprintGraphDifferenceKind> ToDifferenceKind(EDiffType::Type DiffType)
	{
		switch (DiffType)
		{
		case EDiffType::NO_DIFFERENCE:
		case EDiffType::INFO_MESSAGE:
			return {};
		case EDiffType::NODE_ADDED:
			return EBlueprintGraphDifferenceKind::NodeAdded;
		case EDiffType::NODE_REMOVED:
			return EBlueprintGraphDifferenceKind::NodeRemoved;
		case EDiffType::NODE_MOVED:
			return EBlueprintGraphDifferenceKind::NodeMoved;
		case EDiffType::NODE_COMMENT:
			return EBlueprintGraphDifferenceKind::NodeCommentChanged;
		case EDiffType::PIN_LINKEDTO_NUM_DEC:
		case EDiffType::PIN_LINKEDTO_NUM_INC:
		case EDiffType::PIN_LINKEDTO_NODE:
		case EDiffType::PIN_LINKEDTO_PIN:
			return EBlueprintGraphDifferenceKind::PinLinksChanged;
		case EDiffType::PIN_DEFAULT_VALUE:
			return EBlueprintGraphDifferenceKind::PinDefaultChanged;
		case EDiffType::PIN_TYPE_CATEGORY:
		case EDiffType::PIN_TYPE_SUBCATEGORY:
		case EDiffType::PIN_TYPE_SUBCATEGORY_OBJECT:
		case EDiffType::PIN_TYPE_IS_ARRAY:
		case EDiffType::PIN_TYPE_IS_REF:
			return EBlueprintGraphDifferenceKind::PinTypeChanged;
		default:
			return EBlueprintGraphDifferenceKind::NodeChanged;
		}
	}
}

FBlueprintGraphDiff UBlueprintToolset::DiffGraphs(UEdGraph* OldGraph, UEdGraph* NewGraph)
{
	if (!OldGraph || !NewGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("OldGraph and NewGraph must not be null."));
		return {};
	}

	FBlueprintGraphDiff Diff;

	TArray<FGraphDiffControl::FNodeMatch> NodeMatches;
	for (UEdGraphNode* NewNode : NewGraph->Nodes)
	{
		if (!NewNode)
		{
			continue;
		}
		FGraphDiffControl::FNodeMatch NodeMatch = FGraphDiffControl::FindNodeMatch(OldGraph, NewNode, NodeMatches);
		if (NodeMatch.IsValid())
		{
			NodeMatches.Add(NodeMatch);
			FBlueprintGraphNodeMatch& Match = Diff.NodeMatches.AddDefaulted_GetRef();
			Match.OldNode = NodeMatch.OldNode;
			Match.NewNode = NodeMatch.NewNode;
		}
	}

	TArray<FDiffSingleResult> Results;
	FGraphDiffControl::DiffGraphs(OldGraph, NewGraph, Results);
	for (const FDiffSingleResult& Result : Results)
	{
		const TOptional<EBlueprintGraphDifferenceKind> Kind = ToDifferenceKind(Result.Diff);
		if (!Kind.IsSet())
		{
			continue;
		}

		FBlueprintGraphDifference& Difference = Diff.Differences.AddDefaulted_GetRef();
		Difference.Kind = *Kind;
		Difference.Description = Result.DisplayString.ToString();

		// The diff reports a lone added or removed node in Node1, not by old/new position.
		if (*Kind == EBlueprintGraphDifferenceKind::NodeAdded)
		{
			Difference.NewNode = Result.Node1;
		}
		else if (*Kind == EBlueprintGraphDifferenceKind::NodeRemoved)
		{
			Difference.OldNode = Result.Node1;
		}
		else
		{
			// For a moved link the diff's Node1 and Node2 are the nodes the pin linked to, not the pin's owner,
			// so a pin difference always names the node that owns the pin.
			Difference.OldNode = Result.Pin1 ? Result.Pin1->GetOwningNodeUnchecked() : Result.Node1;
			Difference.NewNode = Result.Pin2 ? Result.Pin2->GetOwningNodeUnchecked() : Result.Node2;
		}
		if (Result.Pin1)
		{
			Difference.OldPinName = Result.Pin1->PinName.ToString();
		}
		if (Result.Pin2)
		{
			Difference.NewPinName = Result.Pin2->PinName.ToString();
		}
	}
	return Diff;
}

TArray<FBlueprintFunctionInfo> UBlueprintToolset::ListFunctions(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	return UBlueprintEditorLibrary::ListFunctions(Blueprint);
}

TArray<FBlueprintFunctionInfo> UBlueprintToolset::ListEvents(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	return UBlueprintEditorLibrary::ListEvents(Blueprint);
}

UEdGraph* UBlueprintToolset::AddFunctionGraph(UBlueprint* Blueprint, const FString& GraphName, TOptional<FBlueprintFunctionFlags> Flags)
{
	const FScopedTransaction Transaction(LOCTEXT("AddFunctionGraph", "Add Function Graph"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	auto Finish = [&Flags](UEdGraph* Graph) -> UEdGraph*
	{
		if (Graph && Flags.IsSet())
		{
			if (UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph))
			{
				ApplyFunctionFlags(Editor, Flags.GetValue());
			}
		}
		return Graph;
	};

	for (const FBlueprintFunctionInfo& Event : ListEvents(Blueprint))
	{
		if (Event.Name.ToString() == GraphName && !Event.bIsImplemented)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("\"%s\" is an inherited event-shape function on %s; it must be placed as an event node rather than a function graph."),
				*GraphName, *Blueprint->GetName()));
			return nullptr;
		}
	}
	const FBlueprintFunctionInfo* Matching = nullptr;
	TArray<FBlueprintFunctionInfo> Functions = ListFunctions(Blueprint);
	for (const FBlueprintFunctionInfo& F : Functions)
	{
		if (F.Name.ToString() == GraphName) { Matching = &F; break; }
	}
	if (Matching && Matching->bIsImplemented)
	{
		for (UEdGraph* G : ListGraphs(Blueprint))
		{
			if (G->GetName() == GraphName) { return Finish(G); }
		}
	}
	if (Matching)
	{
		if (UEdGraph* Graph = UBlueprintEditorLibrary::AddFunctionOverride(Blueprint, FName(*GraphName)))
		{
			return Finish(Graph);
		}
	}
	for (UEdGraph* G : ListGraphs(Blueprint))
	{
		if (G->GetName() == GraphName) { return Finish(G); }
	}
	UEdGraph* Graph = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, GraphName);
	return Finish(Graph);
}

UEdGraphNode* UBlueprintToolset::AddEvent(UBlueprint* Blueprint, const FString& EventName, TOptional<FIntPoint> Position)
{
	const FScopedTransaction Transaction(LOCTEXT("AddEvent", "Add Event"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
	if (!EventGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s has no event graph."), *Blueprint->GetName()));
		return nullptr;
	}
	const FIntPoint Pos = Position.IsSet() ? Position.GetValue() : NewEntryPosition(*EventGraph);

	FString Identity = EventName.TrimStartAndEnd();
	Identity.RemoveFromStart(FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Entry)) + TEXT(" "), ESearchCase::CaseSensitive);
	const bool bBareName = !Identity.Contains(UE::BlueprintReferences::MemberSeparator) && !Identity.Contains(UE::BlueprintReferences::PartSeparator)
		&& !Identity.Contains(UE::BlueprintReferences::AssetPathMark);
	const FString Spelled = UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Entry, Identity);
	const FString MemberSuffix = FString(UE::BlueprintReferences::MemberSeparator) + Identity;
	const FString PartSuffix = FString(UE::BlueprintReferences::PartSeparator) + Identity;

	const TArray<FBlueprintFunctionReference> Functions = UE::BlueprintReferences::ListFunctionReferences(*Blueprint);
	const FBlueprintFunctionReference* Known = Functions.FindByPredicate([bBareName, &Spelled, &MemberSuffix, &PartSuffix](const FBlueprintFunctionReference& Function)
	{
		if (Function.EntryReference.IsEmpty())
		{
			return false;
		}
		return bBareName
			? Function.EntryReference.EndsWith(MemberSuffix, ESearchCase::CaseSensitive) || Function.EntryReference.EndsWith(PartSuffix, ESearchCase::CaseSensitive)
			: Function.EntryReference.Equals(Spelled, ESearchCase::CaseSensitive);
	});
	if (bBareName && !Known)
	{
		TArray<FString> Events;
		for (const FBlueprintFunctionReference& Function : Functions)
		{
			if (Function.ImplementedAs == EBlueprintImplementationForm::EventNode && !Function.EntryReference.IsEmpty())
			{
				int32 SeparatorIndex = INDEX_NONE;
				const bool bHasMember = Function.EntryReference.FindLastChar(UE::BlueprintReferences::MemberSeparatorChar, SeparatorIndex)
					|| Function.EntryReference.FindLastChar(UE::BlueprintReferences::PartSeparatorChar, SeparatorIndex);
				Events.AddUnique(bHasMember ? Function.EntryReference.Mid(SeparatorIndex + 1) : Function.EntryReference);
			}
		}
		Events.Sort();
		SortStringsClosestTo(Events, Identity);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("\"%s\" is not an inherited or interface event of %s; add a custom event with \"%s%s\". Events here: %s"),
			*Identity, *Blueprint->GetName(), UE::BlueprintReferences::CustomEventPrefix, *Identity,
			*SummarizeOptions(Events, TEXT("call ListEvents to list them"))));
		return nullptr;
	}
	if (Known && Known->ImplementedAs == EBlueprintImplementationForm::FunctionGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("\"%s\" is an inherited function-shape override on %s; it must be placed as a function graph rather than an event node. Add it with %s."),
			*Identity, *Blueprint->GetName(), *GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, AddFunctionGraph).ToString()));
		return nullptr;
	}

	const FString EntryReference = Known ? Known->EntryReference : Spelled;
	for (UEdGraph* Graph : Blueprint->UbergraphPages)
	{
		if (!Graph)
		{
			continue;
		}
		for (UEdGraphNode* Existing : Graph->Nodes)
		{
			if (Existing && UBlueprintEditorLibrary::GetNodeReference(Existing).Equals(EntryReference, ESearchCase::CaseSensitive))
			{
				return Existing;
			}
		}
	}

	FString Error;
	UEdGraphNode* Node = UE::BlueprintReferences::CreateEntryPoint(*EventGraph, EntryReference, FVector2D(Pos.X, Pos.Y), Error);
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(ToolsetSpelling(Error));
		return nullptr;
	}
	// Some spawners snap Location to the editor grid; the tool places nodes exactly where asked.
	if (Node->GetGraph() == EventGraph)
	{
		UBlueprintEditorLibrary::SetNodePos(Node, Pos);
	}
	return Node;
}

UEdGraph* UBlueprintToolset::AddEventGraph(UBlueprint* Blueprint, const FString& GraphName)
{
	const FScopedTransaction Transaction(LOCTEXT("AddEventGraph", "Add Event Graph"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	if (!FBlueprintEditorUtils::DoesSupportEventGraphs(Blueprint))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is a kind of Blueprint that has no event graphs. Add a function with AddFunctionGraph instead."), *Blueprint->GetName()));
		return nullptr;
	}
	if (!CheckNameFits(GraphName, TEXT("GraphName")))
	{
		return nullptr;
	}
	const FName Name(*GraphName);
	for (UEdGraph* Page : Blueprint->UbergraphPages)
	{
		if (Page && Page->GetFName() == Name)
		{
			return Page;
		}
	}
	const EValidatorResult Validity = FKismetNameValidator(Blueprint).IsValid(GraphName);
	if (Validity == EValidatorResult::AlreadyInUse || Validity == EValidatorResult::LocallyInUse)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is already used by a variable, function, graph, component or param of %s. Choose another name for the event graph page."),
			*GraphName, *Blueprint->GetName()));
		return nullptr;
	}
	if (Validity != EValidatorResult::Ok)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Cannot name an event graph page \"%s\": %s"),
			*GraphName, *INameValidatorInterface::GetErrorText(GraphName, Validity).ToString()));
		return nullptr;
	}
	Blueprint->Modify();
	UEdGraph* Page = FBlueprintEditorUtils::CreateNewGraph(Blueprint, Name, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint, Page);
	return Page;
}

void UBlueprintToolset::RemoveFunctionGraph(UBlueprint* Blueprint, const FString& GraphName)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveFunctionGraph", "Remove Function Graph"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	TArray<FString> GraphNames;
	for (UEdGraph* G : ListGraphs(Blueprint)) { GraphNames.Add(G->GetName()); }
	if (!GraphNames.Contains(GraphName))
	{
		TArray<FString> Suggestions = GraphNames;
		Suggestions.Sort();
		SortStringsClosestTo(Suggestions, GraphName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Graph \"%s\" does not exist in \"%s\". Available graphs: %s"),
			*GraphName, *Blueprint->GetName(), *SummarizeOptions(Suggestions, TEXT("call ListGraphs"))));
		return;
	}
	TArray<FName> Dispatchers = UBlueprintEditorLibrary::ListEventDispatchers(Blueprint);
	if (Dispatchers.Contains(FName(*GraphName)))
	{
		if (!UBlueprintEditorLibrary::RemoveEventDispatcher(Blueprint, FName(*GraphName)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Event dispatcher \"%s\" not found in %s."), *GraphName, *Blueprint->GetName()));
			return;
		}
		return;
	}
	const FName Name(*GraphName);
	const auto FindNamed = [Name](const TArray<TObjectPtr<UEdGraph>>& Graphs) -> UEdGraph*
	{
		const TObjectPtr<UEdGraph>* Found = Graphs.FindByPredicate([Name](const UEdGraph* Graph) { return Graph && Graph->GetFName() == Name; });
		return Found ? Found->Get() : nullptr;
	};
	UEdGraph* Graph = FindNamed(Blueprint->UbergraphPages);
	if (!Graph)
	{
		Graph = FindNamed(Blueprint->MacroGraphs);
	}
	if (Graph)
	{
		if (!Graph->bAllowDeletion)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Graph \"%s\" is the first event graph page of %s and cannot be removed. Remove its nodes by leaving them out of a BlueprintDslToolset Write or Edit instead."),
				*GraphName, *Blueprint->GetName()));
			return;
		}
		Blueprint->Modify();
		UBlueprintEditorLibrary::RemoveGraph(Blueprint, Graph);
		return;
	}
	UBlueprintEditorLibrary::RemoveFunctionGraph(Blueprint, Name);
}

bool UBlueprintToolset::AssertMemberNameFree(UBlueprint* Blueprint, const FString& Kind, const FString& Name, const FString& NewName)
{
	const EValidatorResult Validity = FKismetNameValidator(Blueprint, FName(*Name)).IsValid(NewName);
	if (Validity == EValidatorResult::AlreadyInUse || Validity == EValidatorResult::LocallyInUse)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is already used by a variable, function, graph, component or param of %s. Choose another name for %s \"%s\"."),
			*NewName, *Blueprint->GetName(), *Kind, *Name));
		return false;
	}
	if (Validity != EValidatorResult::Ok)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Cannot rename %s \"%s\" to \"%s\": %s"),
			*Kind, *Name, *NewName, *INameValidatorInterface::GetErrorText(NewName, Validity).ToString()));
		return false;
	}
	return true;
}

UK2Node_CustomEvent* UBlueprintToolset::ReplicableCustomEvent(UEdGraphNode* EventNode, bool bForWrite)
{
	if (!EventNode)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("EventNode must not be null."));
		return nullptr;
	}
	UK2Node_CustomEvent* CustomEvent = Cast<UK2Node_CustomEvent>(EventNode);
	if (!CustomEvent)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a custom event node; only custom events can be replicated. Add one with AddEvent(\"Custom|<Name>\")."),
			*EventNode->GetNodeTitle(ENodeTitleType::ListView).ToString()));
		return nullptr;
	}
	if (bForWrite && CustomEvent->IsOverride())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Custom event \"%s\" overrides an event of the parent class and replicates as that event does. Change the replication in the parent instead."),
			*CustomEvent->CustomFunctionName.ToString()));
		return nullptr;
	}
	return CustomEvent;
}

FBlueprintEventReplicationInfo UBlueprintToolset::GetEventReplication(UEdGraphNode* EventNode)
{
	FBlueprintEventReplicationInfo Info;
	const UK2Node_CustomEvent* CustomEvent = ReplicableCustomEvent(EventNode, false);
	if (!CustomEvent)
	{
		return Info;
	}
	uint32 NetFlags = CustomEvent->GetNetFlags();
	if (CustomEvent->IsOverride())
	{
		const UBlueprint* Blueprint = CustomEvent->GetBlueprint();
		const UFunction* SuperFunction = Blueprint && Blueprint->ParentClass ? FindUField<UFunction>(Blueprint->ParentClass, CustomEvent->CustomFunctionName) : nullptr;
		NetFlags = SuperFunction ? SuperFunction->FunctionFlags : 0;
	}
	if (NetFlags & FUNC_NetMulticast) { Info.Replication = EBlueprintEventReplication::Multicast; }
	else if (NetFlags & FUNC_NetServer) { Info.Replication = EBlueprintEventReplication::RunOnServer; }
	else if (NetFlags & FUNC_NetClient) { Info.Replication = EBlueprintEventReplication::RunOnOwningClient; }
	Info.bReliable = Info.Replication != EBlueprintEventReplication::NotReplicated && (NetFlags & FUNC_NetReliable) != 0;
	return Info;
}

void UBlueprintToolset::SetEventReplication(UEdGraphNode* EventNode, EBlueprintEventReplication Replication, bool bReliable)
{
	const FScopedTransaction Transaction(LOCTEXT("SetEventReplication", "Set Event Replication"));
	UK2Node_CustomEvent* CustomEvent = ReplicableCustomEvent(EventNode, true);
	if (!CustomEvent)
	{
		return;
	}
	if (bReliable && Replication == EBlueprintEventReplication::NotReplicated)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Custom event \"%s\" cannot be reliable without being replicated. Pass a replication other than NOT_REPLICATED, or bReliable false."),
			*CustomEvent->CustomFunctionName.ToString()));
		return;
	}
	uint32 NetFlags = 0;
	switch (Replication)
	{
	case EBlueprintEventReplication::NotReplicated: break;
	case EBlueprintEventReplication::Multicast: NetFlags = FUNC_Net | FUNC_NetMulticast; break;
	case EBlueprintEventReplication::RunOnServer: NetFlags = FUNC_Net | FUNC_NetServer; break;
	case EBlueprintEventReplication::RunOnOwningClient: NetFlags = FUNC_Net | FUNC_NetClient; break;
	}
	if (bReliable)
	{
		NetFlags |= FUNC_NetReliable;
	}
	CustomEvent->Modify();
	CustomEvent->FunctionFlags &= ~(FUNC_Net | FUNC_NetMulticast | FUNC_NetServer | FUNC_NetClient | FUNC_NetReliable);
	CustomEvent->FunctionFlags |= NetFlags;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(CustomEvent->GetBlueprint());
}

void UBlueprintToolset::MoveGraph(UEdGraph* Graph, UEdGraph* BeforeGraph)
{
	const FScopedTransaction Transaction(LOCTEXT("MoveGraph", "Move Graph"));
	if (!Graph || !BeforeGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph and BeforeGraph must not be null."));
		return;
	}
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	const bool bFunction = Blueprint && Blueprint->FunctionGraphs.Contains(Graph);
	const TArray<TObjectPtr<UEdGraph>>* Graphs = bFunction ? &Blueprint->FunctionGraphs
		: Blueprint && Blueprint->MacroGraphs.Contains(Graph) ? &Blueprint->MacroGraphs : nullptr;
	if (!Graphs)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a function or macro graph, which are the graphs with an order to change. Pass one that ListGraphs returns."),
			*Graph->GetName()));
		return;
	}
	const int32 NewIndex = Graphs->IndexOfByKey(BeforeGraph);
	if (NewIndex == INDEX_NONE)
	{
		TArray<FString> Names;
		for (const UEdGraph* Other : *Graphs)
		{
			if (Other && Other != Graph)
			{
				Names.Add(Other->GetName());
			}
		}
		SortStringsClosestTo(Names, BeforeGraph->GetName());
		const TCHAR* Kind = bFunction ? TEXT("function") : TEXT("macro");
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a %s graph of %s, so \"%s\" cannot move before it. Pass another %s graph of %s: %s"),
			*BeforeGraph->GetName(), Kind, *Blueprint->GetName(), *Graph->GetName(), Kind, *Blueprint->GetName(),
			*SummarizeOptions(Names, TEXT("call ListGraphs to list them"))));
		return;
	}
	if (Graph != BeforeGraph)
	{
		FBlueprintEditorUtils::MoveGraphBeforeOtherGraph(Graph, NewIndex, /*bDontRecompile*/ true);
	}
}

void UBlueprintToolset::RenameGraph(UEdGraph* Graph, const FString& NewName)
{
	const FScopedTransaction Transaction(LOCTEXT("RenameGraph", "Rename Graph"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return;
	}
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Graph \"%s\" does not belong to a Blueprint."), *Graph->GetName()));
		return;
	}
	const FString OldName = Graph->GetName();
	if (NewName == OldName)
	{
		return;
	}
	if (IsDispatcherGraph(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is an event dispatcher of %s. Call RenameDispatcher to rename it."), *OldName, *Blueprint->GetName()));
		return;
	}
	for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
	{
		if (Interface.Graphs.Contains(Graph))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Graph \"%s\" implements a function of interface \"%s\" and must keep its name. Rename the function in the interface instead."),
				*OldName, Interface.Interface ? *Interface.Interface->GetName() : TEXT("(missing)")));
			return;
		}
	}
	const bool bIsFunction = Blueprint->FunctionGraphs.Contains(Graph);
	if (!bIsFunction && !Blueprint->MacroGraphs.Contains(Graph) && !Blueprint->UbergraphPages.Contains(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Graph \"%s\" is not a function, macro or event graph page of %s. Pass a graph that ListGraphs returns."), *OldName, *Blueprint->GetName()));
		return;
	}
	UClass* ParentClass = Blueprint->ParentClass;
	if (bIsFunction && ParentClass && ParentClass->FindFunctionByName(Graph->GetFName()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Function \"%s\" overrides a function inherited from %s and must keep its name. Rename the function in %s instead."),
			*OldName, *ParentClass->GetName(), *ParentClass->GetName()));
		return;
	}
	if (!AssertMemberNameFree(Blueprint, TEXT("graph"), OldName, NewName))
	{
		return;
	}
	Blueprint->Modify();
	if (bIsFunction || Blueprint->MacroGraphs.Contains(Graph))
	{
		FBlueprintEditorUtils::RenameGraph(Graph, NewName);
		return;
	}
	// RenameGraph also renames child Blueprints' functions and calls of the old name, which an event graph page is not.
	const FName OldFName = Graph->GetFName();
	Graph->Modify();
	Graph->Rename(*NewName, Graph->GetOuter(), REN_DontCreateRedirectors);
	Blueprint->NotifyGraphRenamed(Graph, OldFName, Graph->GetFName());
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

// -------------------------------------------------------------------------
// Function / event dispatcher parameters
// -------------------------------------------------------------------------

TOptional<FEdGraphPinType> UBlueprintToolset::ApplyContainer(const FEdGraphPinType& PinType, TOptional<EBlueprintContainerType> ContainerType)
{
	if (!ContainerType.IsSet())
	{
		return PinType;
	}
	switch (ContainerType.GetValue())
	{
	case EBlueprintContainerType::Array:
		return UBlueprintEditorLibrary::GetArrayType(PinType);
	case EBlueprintContainerType::Set:
	{
		// GetSetType swaps an element it can't hash for Integer instead of failing, so refuse before calling it.
		FEdGraphPinType Requested = PinType;
		Requested.ContainerType = EPinContainerType::Set;
		if (!CheckContainerHashable(Requested, UBlueprintEditorLibrary::PinTypeToText(Requested)))
		{
			return {};
		}
		return UBlueprintEditorLibrary::GetSetType(PinType);
	}
	case EBlueprintContainerType::Map:
	{
		// PinType is the map's value, which is not hashed; the String key always can be.
		const FEdGraphPinType KeyType = UBlueprintEditorLibrary::GetBasicTypeByName(TEXT("string"));
		return UBlueprintEditorLibrary::GetMapType(KeyType, PinType);
	}
	default:
		return PinType;
	}
}

bool UBlueprintToolset::CheckContainerHashable(const FEdGraphPinType& PinType, const FString& TypeText)
{
	const FString Refusal = ContainerHashRefusal(PinType, TypeText);
	if (!Refusal.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(Refusal);
	}
	return Refusal.IsEmpty();
}

FString UBlueprintToolset::FindVariableTypeRefusal(const FEdGraphPinType& Type, const FString& TypeText)
{
	for (const UObject* Terminal : { Type.PinSubCategoryObject.Get(), Type.PinValueType.TerminalSubCategoryObject.Get() })
	{
		FString Refusal = BlueprintTypeRefusal(Terminal, TypeText);
		if (!Refusal.IsEmpty())
		{
			return Refusal;
		}
	}
	// The words read any class before the interface word, and a property of a class that is not an interface is not an interface reference.
	for (const TPair<FName, const UObject*>& Terminal : { TPair<FName, const UObject*>(Type.PinCategory, Type.PinSubCategoryObject.Get()),
		TPair<FName, const UObject*>(Type.PinValueType.TerminalCategory, Type.PinValueType.TerminalSubCategoryObject.Get()) })
	{
		const UClass* Class = Cast<UClass>(Terminal.Value);
		if (Terminal.Key == UEdGraphSchema_K2::PC_Interface && Class && !Class->HasAnyClassFlags(CLASS_Interface))
		{
			return FString::Printf(TEXT(
				"Type \"%s\" asks for an interface reference to %s, which is not an interface. Name an interface class, or spell \"%s Object Reference\" for an object reference."),
				*TypeText, *Class->GetName(), *Class->GetName());
		}
	}
	return ContainerHashRefusal(Type, TypeText);
}

TOptional<FEdGraphPinType> UBlueprintToolset::ApplyPassingMode(UEdGraph* Graph, const FEdGraphPinType& PinType, bool bInputParam, bool bPassByReference, bool bIsConst)
{
	if (!bPassByReference && !bIsConst)
	{
		return PinType;
	}
	if (bIsConst && !bPassByReference)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT(
			"is_const requires pass_by_reference; a by-value param is already a copy. Pass both flags to match a C++ delegate param declared 'const T&'."));
		return {};
	}
	if (!bInputParam)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT(
			"pass_by_reference is only valid on input params. An output param already matches a C++ delegate param declared 'T&'; add it with input_param=False and neither flag."));
		return {};
	}
	if (IsDispatcherGraph(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Event dispatcher \"%s\" params are passed by value; pass_by_reference is not supported on dispatchers."), *Graph->GetName()));
		return {};
	}
	return UBlueprintEditorLibrary::GetReferenceType(PinType, bPassByReference, bIsConst);
}

FString UBlueprintToolset::PinTypeLabel(const FEdGraphPinType& PinType)
{
	const FString Schema = UBlueprintEditorLibrary::PinTypeToJsonSchema(PinType, nullptr);
	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Schema);
	if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
	{
		FString Title;
		if (JsonObject->TryGetStringField(TEXT("title"), Title) && !Title.IsEmpty())
		{
			return Title;
		}
	}
	FString Collapsed = Schema;
	Collapsed.ReplaceInline(TEXT("\r"), TEXT(" "));
	Collapsed.ReplaceInline(TEXT("\n"), TEXT(" "));
	Collapsed.ReplaceInline(TEXT("\t"), TEXT(" "));
	while (Collapsed.Contains(TEXT("  "))) { Collapsed.ReplaceInline(TEXT("  "), TEXT(" ")); }
	return Collapsed.TrimStartAndEnd();
}

FString UBlueprintToolset::PinTypeDescription(const FEdGraphPinType& PinType)
{
	const FString Label = PinTypeLabel(PinType);
	bool bPassByReference = false, bIsConst = false;
	UBlueprintEditorLibrary::GetPinTypeReferenceFlags(PinType, bPassByReference, bIsConst);
	if (!bPassByReference)
	{
		return Label;
	}
	return FString::Printf(TEXT("%s, pass_by_reference=True, is_const=%s"), *Label, bIsConst ? TEXT("True") : TEXT("False"));
}

TArray<FBlueprintPinInfo> UBlueprintToolset::ParamPinInfos(UEdGraph* FunctionGraph, bool bInputParam)
{
	TArray<FBlueprintPinInfo> Pins;
	for (UEdGraphNode* Node : FindNodes(FunctionGraph))
	{
		if (bInputParam ? Node->IsA<UK2Node_FunctionEntry>() : Node->IsA<UK2Node_FunctionResult>())
		{
			FBlueprintNodeInfo Info = GetNodeInfo(Node);
			Pins = bInputParam ? MoveTemp(Info.OutputPins) : MoveTemp(Info.InputPins);
			break;
		}
	}
	Pins.RemoveAll([](const FBlueprintPinInfo& P) { return P.TypeId == TEXT("Exec"); });
	return Pins;
}

bool UBlueprintToolset::ParamNameExists(UEdGraph* FunctionGraph, const FString& ParamName, bool bInputParam)
{
	for (const FBlueprintPinInfo& P : ParamPinInfos(FunctionGraph, bInputParam))
	{
		if (P.Name == ParamName) { return true; }
	}
	return false;
}

bool UBlueprintToolset::AssertDispatcherInputOnly(UEdGraph* Graph, bool bInputParam)
{
	if (bInputParam)
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Event dispatcher \"%s\" only supports input parameters."), *Graph->GetName()));
	return false;
}

TOptional<FBlueprintPinID> UBlueprintToolset::AddDispatcherParam(UEdGraph* Graph, const FString& ParamName, const FEdGraphPinType& PinType)
{
	UBlueprint* Blueprint = Cast<UBlueprint>(Graph->GetOuter());
	const FString DispatcherName = Graph->GetName();
	if (!UBlueprintEditorLibrary::AddEventDispatcherParameter(Blueprint, FName(*DispatcherName), FName(*ParamName), PinType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to add parameter \"%s\" to dispatcher \"%s\"."), *ParamName, *DispatcherName));
		return {};
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	TArray<UK2Node*> Nodes;
	if (Editor) { Editor->ListAllNodes(Nodes); }
	if (Nodes.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not find newly added pin \"%s\"."), *ParamName));
		return {};
	}
	for (const FBlueprintGraphPin& Pin : ListPins(Nodes[0], EGPD_Output))
	{
		if (UBlueprintGraphPinLibrary::GetPinName(Pin).ToString() == ParamName)
		{
			return PinToId(Pin);
		}
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not find newly added pin \"%s\"."), *ParamName));
	return {};
}

TOptional<FBlueprintPinID> UBlueprintToolset::ParamCollision(UEdGraph* Graph, const FString& ParamName, const FEdGraphPinType& RequestedType, bool bInputParam, bool& bOutRaised)
{
	bOutRaised = false;
	TArray<FBlueprintPinInfo> Infos = ParamPinInfos(Graph, bInputParam);
	const FBlueprintPinInfo* Existing = nullptr;
	for (const FBlueprintPinInfo& P : Infos)
	{
		if (P.Name == ParamName) { Existing = &P; break; }
	}
	if (!Existing)
	{
		return {};
	}
	const FEdGraphPinType ExistingType = UBlueprintGraphPinLibrary::GetPinType(ResolvePin(Existing->PinId));
	bool bExistingRef = false, bExistingConst = false, bRequestedRef = false, bRequestedConst = false;
	UBlueprintEditorLibrary::GetPinTypeReferenceFlags(ExistingType, bExistingRef, bExistingConst);
	UBlueprintEditorLibrary::GetPinTypeReferenceFlags(RequestedType, bRequestedRef, bRequestedConst);
	const bool bSameShape = UBlueprintEditorLibrary::PinTypeToJsonSchema(ExistingType, nullptr) == UBlueprintEditorLibrary::PinTypeToJsonSchema(RequestedType, nullptr);
	if (bSameShape && bExistingRef == bRequestedRef && (!bExistingRef || bExistingConst == bRequestedConst))
	{
		return Existing->PinId;
	}
	TArray<FString> Names;
	for (const FBlueprintPinInfo& P : Infos) { Names.Add(P.Name); }
	Names.Sort();
	SortStringsClosestTo(Names, ParamName);
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Param \"%s\" already exists as %s, and %s was requested. Reuse it as-is, or add a param with a unique name. Names already in use: %s"),
		*ParamName, *PinTypeDescription(ExistingType), *PinTypeDescription(RequestedType),
		*SummarizeOptions(Names, TEXT("call GetNodeInfos on the function entry/return node"))));
	bOutRaised = true;
	return {};
}

namespace
{
	// Collects the call sites and macro instances whose pins carry a parameter's name, as the details panel does.
	struct FParamCallSitesHelper : public FBasePinChangeHelper
	{
		TSet<UK2Node*> CallSites;

		virtual void EditMacroInstance(UK2Node_MacroInstance* MacroInstance, UBlueprint* Blueprint) override
		{
			CallSites.Add(MacroInstance);
		}

		virtual void EditCallSite(UK2Node_CallFunction* CallSite, UBlueprint* Blueprint) override
		{
			CallSites.Add(CallSite);
		}
	};

	// The nodes of Blueprint that read or write variable Name of Scope (a member when Scope is null).
	TArray<UK2Node*> NodesForVariable(const UBlueprint& Blueprint, FName Name, const UStruct* Scope)
	{
		TArray<UK2Node*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node>(&Blueprint, Nodes);
		Nodes.RemoveAll([Name, Scope](const UK2Node* Node) { return !Node->ReferencesVariable(Name, Scope); });
		return Nodes;
	}

	/** Rebuilds a terminal node's pins from its parameter list and refreshes every call site. Only the pin of ParamName, the
	 *  param being changed, is never kept as an orphan; any other orphaned pin keeps its links, as the details panel leaves it. */
	void RefreshParamTerminal(UK2Node_EditablePinBase& Node, FName ParamName)
	{
		for (UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin && Pin->PinName == ParamName)
			{
				Pin->SetSavePinIfOrphaned(false);
			}
		}
		Node.ReconstructNode();
		GetDefault<UEdGraphSchema_K2>()->HandleParameterDefaultValueChanged(&Node);
	}
}

FBlueprintPinID UBlueprintToolset::AddFunctionParamWithType(UEdGraph* Graph, const FString& ParamName, FEdGraphPinType PinType, bool bInputParam, const FBlueprintFunctionParamOptions& Options)
{
	const TOptional<FEdGraphPinType> Contained = ApplyContainer(PinType, Options.ContainerType);
	if (!Contained.IsSet())
	{
		return FBlueprintPinID();
	}
	TOptional<FEdGraphPinType> Passed = ApplyPassingMode(Graph, Contained.GetValue(), bInputParam, Options.bPassByReference.Get(false), Options.bIsConst.Get(false));
	if (!Passed.IsSet())
	{
		return FBlueprintPinID();
	}
	PinType = Passed.GetValue();
	if (!CheckNameFits(ParamName, TEXT("ParamName")))
	{
		return FBlueprintPinID();
	}
	bool bRaised = false;
	if (IsDispatcherGraph(Graph))
	{
		if (!AssertDispatcherInputOnly(Graph, bInputParam))
		{
			return FBlueprintPinID();
		}
		TOptional<FBlueprintPinID> Existing = ParamCollision(Graph, ParamName, PinType, true, bRaised);
		if (bRaised) { return FBlueprintPinID(); }
		if (Existing.IsSet()) { return Existing.GetValue(); }
		TOptional<FBlueprintPinID> Added = AddDispatcherParam(Graph, ParamName, PinType);
		return Added.Get(FBlueprintPinID());
	}
	TOptional<FBlueprintPinID> Existing = ParamCollision(Graph, ParamName, PinType, bInputParam, bRaised);
	if (bRaised) { return FBlueprintPinID(); }
	if (Existing.IsSet()) { return Existing.GetValue(); }

	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Could not get graph editor."));
		return FBlueprintPinID();
	}
	if (bInputParam)
	{
		FBlueprintGraphPin Pin = Editor->AddGraphInputParameter(FName(*ParamName), PinType, FString());
		// As the details panel adds a param, the callers follow, which also gives back a pin a removal left them without.
		for (UK2Node_EditablePinBase* Terminal : ParamTerminalNodes(Graph, true))
		{
			RefreshParamTerminal(*Terminal, FName(*ParamName));
		}
		return PinToId(Pin);
	}
	UK2Node_FunctionResult* ResultNode = Editor->AddGraphOutputParameter(FName(*ParamName), PinType);
	if (!ResultNode)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to add output param \"%s\"."), *ParamName));
		return FBlueprintPinID();
	}
	for (UK2Node_EditablePinBase* Terminal : ParamTerminalNodes(Graph, false))
	{
		RefreshParamTerminal(*Terminal, FName(*ParamName));
	}
	FBlueprintNodeInfo NodeInfo = GetNodeInfo(ResultNode);
	for (const FBlueprintPinInfo& P : NodeInfo.InputPins)
	{
		if (P.Name == ParamName) { return P.PinId; }
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Added output param \"%s\", but could not find a pin by that name afterward."), *ParamName));
	return FBlueprintPinID();
}

FBlueprintPinID UBlueprintToolset::AddFunctionParam(UEdGraph* Graph, const FString& ParamName, const FString& ParamType, bool bInputParam, const FBlueprintFunctionParamOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddFunctionParam", "Add Function Param"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return FBlueprintPinID();
	}
	TOptional<FEdGraphPinType> PinType = MakeVariableType(ParamType, Options.ContainerType, true);
	if (!PinType.IsSet())
	{
		return FBlueprintPinID();
	}
	return AddFunctionParamWithType(Graph, ParamName, PinType.GetValue(), bInputParam, Options);
}

void UBlueprintToolset::RemoveFunctionParam(UEdGraph* Graph, const FString& ParamName, bool bInputParam)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveFunctionParam", "Remove Function Param"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return;
	}
	if (IsDispatcherGraph(Graph))
	{
		if (!AssertDispatcherInputOnly(Graph, bInputParam)) { return; }
		if (!ParamNameExists(Graph, ParamName, true))
		{
			TArray<FString> Names;
			for (const FBlueprintPinInfo& P : ParamPinInfos(Graph, true)) { Names.Add(P.Name); }
			SortStringsClosestTo(Names, ParamName);
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Param \"%s\" does not exist on dispatcher \"%s\". Available params: %s"),
				*ParamName, *Graph->GetName(), *SummarizeOptions(Names, TEXT("call GetNodeInfos on the dispatcher signature node"))));
			return;
		}
		UBlueprint* Blueprint = Cast<UBlueprint>(Graph->GetOuter());
		if (!UBlueprintEditorLibrary::RemoveEventDispatcherParameter(Blueprint, FName(*Graph->GetName()), FName(*ParamName)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to remove parameter \"%s\" from dispatcher \"%s\"."), *ParamName, *Graph->GetName()));
		}
		return;
	}
	if (!ParamNameExists(Graph, ParamName, bInputParam))
	{
		TArray<FString> Names;
		for (const FBlueprintPinInfo& P : ParamPinInfos(Graph, bInputParam)) { Names.Add(P.Name); }
		SortStringsClosestTo(Names, ParamName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Param \"%s\" does not exist. Available %s params: %s"),
			*ParamName, bInputParam ? TEXT("input") : TEXT("output"),
			*SummarizeOptions(Names, TEXT("call GetNodeInfos on the function entry/return node"))));
		return;
	}
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraphChecked(Graph);
	const FName ParamFName(*ParamName);
	const TArray<UK2Node_EditablePinBase*> Terminals = ParamTerminalNodes(Graph, bInputParam);
	// A param this function does not define is the overridden base function's: removing it here would only cut the callers off it.
	if (!Terminals.ContainsByPredicate([ParamFName](const UK2Node_EditablePinBase* Terminal) { return Terminal->UserDefinedPinExists(ParamFName); }))
	{
		const UFunction* BaseFunction = Blueprint->ParentClass ? Blueprint->ParentClass->FindFunctionByName(Graph->GetFName()) : nullptr;
		for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
		{
			BaseFunction = BaseFunction ? BaseFunction : (Interface.Interface ? Interface.Interface->FindFunctionByName(Graph->GetFName()) : nullptr);
		}
		const UClass* Declaring = BaseFunction ? BaseFunction->GetOwnerClass() : nullptr;
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Param \"%s\" is inherited from the overridden base function %s::%s, not defined by this function, so it cannot be removed here. Change it on the declaring class %s."),
			*ParamName, Declaring ? *Declaring->GetName() : TEXT("(unknown)"), *Graph->GetName(), Declaring ? *Declaring->GetName() : TEXT("that declares the function")));
		return;
	}
	/** Removing the pin breaks the body's links to it, but a refreshed caller keeps a linked or set pin as an orphan that
	 *  no longer compiles, so the callers' links to the param go first. */
	FParamCallSitesHelper Helper;
	Helper.Broadcast(Blueprint, Terminals[0], Graph);
	for (UK2Node* CallSite : Helper.CallSites)
	{
		if (UEdGraphPin* Pin = CallSite->FindPin(ParamFName, bInputParam ? EGPD_Input : EGPD_Output))
		{
			CallSite->Modify();
			Pin->BreakAllPinLinks(/*bNotifyNodes*/ true);
			Pin->SetSavePinIfOrphaned(false);
		}
	}
	// As the details panel removes a param: from every entry or result node, each rebuilt, which refreshes the callers.
	for (UK2Node_EditablePinBase* Terminal : Terminals)
	{
		Terminal->Modify();
		Terminal->RemoveUserDefinedPinByName(ParamFName);
	}
	for (UK2Node_EditablePinBase* Terminal : Terminals)
	{
		RefreshParamTerminal(*Terminal, ParamFName);
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

TArray<UK2Node_EditablePinBase*> UBlueprintToolset::ParamTerminalNodes(UEdGraph* Graph, bool bInputParam)
{
	TArray<UK2Node_EditablePinBase*> Nodes;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (bInputParam ? Node->IsA<UK2Node_FunctionEntry>() : Node->IsA<UK2Node_FunctionResult>())
		{
			Nodes.Add(CastChecked<UK2Node_EditablePinBase>(Node));
		}
	}
	return Nodes;
}

bool UBlueprintToolset::AssertParamEditable(UEdGraph* Graph, const FString& ParamName, bool bInputParam)
{
	if (Graph && IsDispatcherGraph(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is an event dispatcher; its params can only be added and removed, with AddFunctionParam and RemoveFunctionParam."),
			*Graph->GetName()));
		return false;
	}
	if (!FunctionGraphEditor(Graph) || !Graph)
	{
		return false;
	}
	if (!ParamNameExists(Graph, ParamName, bInputParam))
	{
		TArray<FString> Names;
		for (const FBlueprintPinInfo& P : ParamPinInfos(Graph, bInputParam)) { Names.Add(P.Name); }
		SortStringsClosestTo(Names, ParamName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Param \"%s\" does not exist on \"%s\". Available %s params: %s"),
			*ParamName, *Graph->GetName(), bInputParam ? TEXT("input") : TEXT("output"),
			*SummarizeOptions(Names, TEXT("call GetNodeInfos on the function entry/return node"))));
		return false;
	}
	return true;
}

void UBlueprintToolset::RenameFunctionParam(UEdGraph* Graph, const FString& ParamName, const FString& NewName, bool bInputParam)
{
	const FScopedTransaction Transaction(LOCTEXT("RenameFunctionParam", "Rename Function Param"));
	if (!AssertParamEditable(Graph, ParamName, bInputParam) || NewName == ParamName)
	{
		return;
	}
	if (NewName.IsEmpty() || NewName.Len() >= NAME_SIZE || NewName.Equals(TEXT("None"), ESearchCase::IgnoreCase)
		|| NewName.Equals(TEXT("Self"), ESearchCase::IgnoreCase))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" cannot name a param: give a non-empty name shorter than %d characters other than None or Self."), *NewName, NAME_SIZE));
		return;
	}
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraphChecked(Graph);
	const FName OldFName(*ParamName);
	const FName NewFName(*NewName);
	TArray<UK2Node_EditablePinBase*> Terminals = ParamTerminalNodes(Graph, true);
	Terminals.Append(ParamTerminalNodes(Graph, false));
	for (UK2Node_EditablePinBase* Terminal : Terminals)
	{
		if (Terminal->RenameUserDefinedPin(OldFName, NewFName, /*bTest*/ true) == ERenamePinResult_NameCollision)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"\"%s\" is already the name of a param or local variable of \"%s\". Choose another name for \"%s\"."),
				*NewName, *Graph->GetName(), *ParamName));
			return;
		}
	}
	UK2Node_EditablePinBase* Owner = ParamTerminalNodes(Graph, bInputParam)[0];
	FParamCallSitesHelper Helper;
	Helper.Broadcast(Blueprint, Owner, Graph);
	TSet<UK2Node*> NodesToRename = MoveTemp(Helper.CallSites);
	// A call keeps the pin of a removed param as an orphan; renaming onto a pin it already has would skip that call.
	for (UK2Node* Node : NodesToRename)
	{
		if (Node->RenameUserDefinedPin(OldFName, NewFName, /*bTest*/ true) == ERenamePinResult_NameCollision)
		{
			const UEdGraphPin* Taken = Node->FindPin(NewFName);
			const bool bOrphaned = Taken && Taken->bOrphanedPin;
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Node \"%s\" in graph \"%s\" already has %s \"%s\". Choose another name for \"%s\"%s."),
				*Node->GetNodeTitle(ENodeTitleType::ListView).ToString(), *Node->GetGraph()->GetName(),
				bOrphaned ? TEXT("an orphaned pin") : TEXT("a pin"), *NewName, *ParamName,
				bOrphaned ? TEXT(", or remove the orphaned pin from that node first") : TEXT("")));
			return;
		}
	}
	for (UK2Node_EditablePinBase* Terminal : Terminals)
	{
		Terminal->Modify();
		NodesToRename.Add(Terminal);
	}
	for (UK2Node* Node : NodesToRename)
	{
		Node->RenameUserDefinedPin(OldFName, NewFName, /*bTest*/ false);
	}
	for (UK2Node_EditablePinBase* Terminal : Terminals)
	{
		for (TSharedPtr<FUserPinInfo>& UserPin : Terminal->UserDefinedPins)
		{
			if (UserPin.IsValid() && UserPin->PinName == OldFName)
			{
				UserPin->PinName = NewFName;
			}
		}
	}
	if (bInputParam)
	{
		TArray<UK2Node_Variable*> VariableNodes;
		Graph->GetNodesOfClass(VariableNodes);
		for (UK2Node_Variable* VariableNode : VariableNodes)
		{
			/** The palette places a param's getter as a local member scoped to this function; a self member of the name is
			 *  read as the param too. A getter with a target reads a member of another object, never this function's param. */
			const FMemberReference& Reference = VariableNode->VariableReference;
			const bool bParamScope = Reference.IsLocalScope() && Reference.GetMemberScopeName() == Graph->GetName();
			if (bParamScope && VariableNode->GetVarName() == OldFName)
			{
				// HandleVariableRenamed resolves a class member, which a local reference has none of, so the param's getter is renamed here.
				VariableNode->Modify();
				VariableNode->VariableReference.SetLocalMember(NewFName, Reference.GetMemberScopeName(), Reference.GetMemberGuid());
				VariableNode->RenameUserDefinedPin(OldFName, NewFName);
			}
			else if (Reference.IsSelfContext() && VariableNode->ReferencesVariable(OldFName, nullptr))
			{
				VariableNode->HandleVariableRenamed(Blueprint, Blueprint->GeneratedClass, Graph, OldFName, NewFName);
			}
		}
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

void UBlueprintToolset::SetFunctionParamType(UEdGraph* Graph, const FString& ParamName, const FString& ParamType, bool bInputParam, const FBlueprintFunctionParamOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("SetFunctionParamType", "Set Function Param Type"));
	if (!AssertParamEditable(Graph, ParamName, bInputParam))
	{
		return;
	}
	TOptional<FEdGraphPinType> BaseType = MakeVariableType(ParamType, Options.ContainerType, true);
	if (!BaseType.IsSet())
	{
		return;
	}
	const TOptional<FEdGraphPinType> Contained = ApplyContainer(BaseType.GetValue(), Options.ContainerType);
	if (!Contained.IsSet())
	{
		return;
	}
	TOptional<FEdGraphPinType> NewType = ApplyPassingMode(Graph, Contained.GetValue(), bInputParam,
		Options.bPassByReference.Get(false), Options.bIsConst.Get(false));
	if (!NewType.IsSet())
	{
		return;
	}
	const FName PinName(*ParamName);
	for (UK2Node_EditablePinBase* Terminal : ParamTerminalNodes(Graph, bInputParam))
	{
		for (TSharedPtr<FUserPinInfo>& UserPin : Terminal->UserDefinedPins)
		{
			if (UserPin.IsValid() && UserPin->PinName == PinName)
			{
				Terminal->Modify();
				UserPin->PinType = NewType.GetValue();
				// An input passed by reference is const on a function with no outputs, as the details panel sets it.
				if (!UserPin->PinType.bIsConst && Terminal->ShouldUseConstRefParams())
				{
					UserPin->PinType.bIsConst = UserPin->PinType.IsArray() || UserPin->PinType.bIsReference;
				}
				UserPin->PinDefaultValue.Reset();
			}
		}
		RefreshParamTerminal(*Terminal, PinName);
	}
}

void UBlueprintToolset::MoveFunctionParam(UEdGraph* Graph, const FString& ParamName, int32 NewIndex, bool bInputParam)
{
	const FScopedTransaction Transaction(LOCTEXT("MoveFunctionParam", "Move Function Param"));
	if (!AssertParamEditable(Graph, ParamName, bInputParam))
	{
		return;
	}
	const FName PinName(*ParamName);
	for (UK2Node_EditablePinBase* Terminal : ParamTerminalNodes(Graph, bInputParam))
	{
		const int32 OldIndex = Terminal->UserDefinedPins.IndexOfByPredicate(
			[PinName](const TSharedPtr<FUserPinInfo>& UserPin) { return UserPin.IsValid() && UserPin->PinName == PinName; });
		if (OldIndex == INDEX_NONE)
		{
			continue;
		}
		if (!Terminal->UserDefinedPins.IsValidIndex(NewIndex))
		{
			TArray<FString> Order;
			for (const TSharedPtr<FUserPinInfo>& UserPin : Terminal->UserDefinedPins)
			{
				Order.Add(UserPin.IsValid() ? UserPin->PinName.ToString() : FString());
			}
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Index %d is out of range for the %s params of \"%s\"; pass 0 to %d. Current order: %s"),
				NewIndex, bInputParam ? TEXT("input") : TEXT("output"), *Graph->GetName(), Terminal->UserDefinedPins.Num() - 1,
				*FString::Join(Order, TEXT(", "))));
			return;
		}
		if (OldIndex == NewIndex)
		{
			continue;
		}
		Terminal->Modify();
		TSharedPtr<FUserPinInfo> Moved = Terminal->UserDefinedPins[OldIndex];
		Terminal->UserDefinedPins.RemoveAt(OldIndex);
		Terminal->UserDefinedPins.Insert(MoveTemp(Moved), NewIndex);
		RefreshParamTerminal(*Terminal, FName(*ParamName));
	}
}

FBlueprintPinID UBlueprintToolset::AddStructFunctionParam(UEdGraph* Graph, const FString& ParamName, UScriptStruct* StructType, bool bInputParam, const FBlueprintFunctionParamOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddStructFunctionParam", "Add Struct Function Param"));
	if (!Graph || !StructType)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph and StructType must not be null."));
		return FBlueprintPinID();
	}
	if (!CheckBlueprintType(StructType))
	{
		return FBlueprintPinID();
	}
	return AddFunctionParamWithType(Graph, ParamName, UBlueprintEditorLibrary::GetStructType(StructType), bInputParam, Options);
}

FBlueprintPinID UBlueprintToolset::AddObjectFunctionParam(UEdGraph* Graph, const FString& ParamName, UClass* ObjectClass, bool bInputParam, const FBlueprintFunctionParamOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddObjectFunctionParam", "Add Object Function Param"));
	if (!Graph || !ObjectClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph and ObjectClass must not be null."));
		return FBlueprintPinID();
	}
	if (!CheckBlueprintType(ObjectClass))
	{
		return FBlueprintPinID();
	}
	return AddFunctionParamWithType(Graph, ParamName, UBlueprintEditorLibrary::GetObjectReferenceType(ObjectClass), bInputParam, Options);
}

FBlueprintFunctionFlags UBlueprintToolset::GetFunctionFlags(UEdGraph* Graph)
{
	FBlueprintFunctionFlags Flags;
	UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph);
	if (!Editor)
	{
		return Flags;
	}
	if (Editor->IsFunctionPrivate()) { Flags.Access = EBlueprintFunctionAccessSpecifier::Private; }
	else if (Editor->IsFunctionProtected()) { Flags.Access = EBlueprintFunctionAccessSpecifier::Protected; }
	else { Flags.Access = EBlueprintFunctionAccessSpecifier::Public; }
	Flags.bIsPure = Editor->IsPureFunction();
	Flags.bIsConst = Editor->IsConstFunction();
	Flags.bIsExec = Editor->IsExecFunction();
	Flags.bIsThreadSafe = Editor->IsThreadSafeFunction();
	Flags.bIsCallInEditor = Editor->IsCallInEditorFunction();
	Flags.bIsUnsafeDuringActorConstruction = Editor->IsUnsafeDuringActorConstructionFunction();
	Flags.bIsDeprecated = Editor->IsDeprecatedFunction();
	Flags.DeprecationMessage = Editor->GetDeprecationMessageOnFunction().ToString();
	Flags.Category = Editor->GetFunctionCategory().BuildSourceString();
	Flags.Tooltip = Editor->GetFunctionTooltip().ToString();
	Flags.Keywords = Editor->GetFunctionKeywords().ToString();
	Flags.CompactNodeTitle = Editor->GetFunctionCompactNodeTitle().ToString();
	return Flags;
}

void UBlueprintToolset::ApplyFunctionFlags(UBlueprintGraphEditor* GraphEditor, const FBlueprintFunctionFlags& Flags)
{
	if (!GraphEditor) { return; }
	if (Flags.Access.IsSet())
	{
		switch (Flags.Access.GetValue())
		{
		case EBlueprintFunctionAccessSpecifier::Public: GraphEditor->SetFunctionIsPublic(); break;
		case EBlueprintFunctionAccessSpecifier::Protected: GraphEditor->SetFunctionIsProtected(); break;
		case EBlueprintFunctionAccessSpecifier::Private: GraphEditor->SetFunctionIsPrivate(); break;
		}
	}
	if (Flags.bIsPure.IsSet()) { GraphEditor->SetIsPureFunction(Flags.bIsPure.GetValue()); }
	if (Flags.bIsConst.IsSet()) { GraphEditor->SetIsConstFunction(Flags.bIsConst.GetValue()); }
	if (Flags.bIsExec.IsSet()) { GraphEditor->SetIsExecFunction(Flags.bIsExec.GetValue()); }
	if (Flags.bIsThreadSafe.IsSet()) { GraphEditor->SetIsThreadSafeFunction(Flags.bIsThreadSafe.GetValue()); }
	if (Flags.bIsCallInEditor.IsSet()) { GraphEditor->SetIsCallInEditorFunction(Flags.bIsCallInEditor.GetValue()); }
	if (Flags.bIsUnsafeDuringActorConstruction.IsSet()) { GraphEditor->SetIsUnsafeDuringActorConstructionFunction(Flags.bIsUnsafeDuringActorConstruction.GetValue()); }
	if (Flags.bIsDeprecated.IsSet()) { GraphEditor->SetIsDeprecatedFunction(Flags.bIsDeprecated.GetValue()); }
	if (Flags.DeprecationMessage.IsSet()) { GraphEditor->SetDeprecationMessageOnFunction(FText::FromString(Flags.DeprecationMessage.GetValue())); }
	if (Flags.Category.IsSet()) { GraphEditor->SetFunctionCategory(FText::FromString(Flags.Category.GetValue())); }
	if (Flags.Tooltip.IsSet()) { GraphEditor->SetFunctionTooltip(FText::FromString(Flags.Tooltip.GetValue())); }
	if (Flags.Keywords.IsSet()) { GraphEditor->SetFunctionKeywords(FText::FromString(Flags.Keywords.GetValue())); }
	if (Flags.CompactNodeTitle.IsSet()) { GraphEditor->SetFunctionCompactNodeTitle(FText::FromString(Flags.CompactNodeTitle.GetValue())); }
}

void UBlueprintToolset::SetFunctionFlags(UEdGraph* Graph, const FBlueprintFunctionFlags& Flags)
{
	const FScopedTransaction Transaction(LOCTEXT("SetFunctionFlags", "Set Function Flags"));
	if (UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph))
	{
		ApplyFunctionFlags(Editor, Flags);
	}
}

// -------------------------------------------------------------------------
// Delegate / Create Event nodes
// -------------------------------------------------------------------------

FString UBlueprintToolset::GetCreateEventFunction(UK2Node_CreateDelegate* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return FString();
	}
	const FName Name = UBlueprintEditorLibrary::GetCreateDelegateFunction(Node);
	return Name.IsNone() ? FString() : Name.ToString();
}

FString UBlueprintToolset::NameInUseHint(const FString& RequestedName)
{
	if (RequestedName.IsEmpty()) { return FString(); }
	return FString::Printf(TEXT("The name \"%s\" may already be in use by another member. "), *RequestedName);
}

FString UBlueprintToolset::DelegateBindingError(UK2Node_CreateDelegate* Node, const FString& FunctionName, const FString& Remedy)
{
	const FString Signature = GetDelegateSignature(Node);
	if (Signature.IsEmpty())
	{
		return FString::Printf(TEXT(
			"Cannot bind \"%s\": this Create Event node has no delegate signature to match against. Connect its OutputDelegate pin to a delegate input pin, then bind."),
			*FunctionName);
	}
	TArray<FString> Compatible;
	for (const FName& N : UBlueprintEditorLibrary::ListCompatibleFunctionsForDelegate(Node)) { Compatible.Add(N.ToString()); }
	Compatible.Sort();
	SortStringsClosestTo(Compatible, FunctionName);
	const FString Actual = UBlueprintEditorLibrary::DescribeFunctionInDelegateScope(Node, UE::GraphDsl::Names::FindExistingName(FunctionName));
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("\"%s\" is not a compatible function for this Create Event node."), *FunctionName));
	Lines.Add(FString::Printf(TEXT("Required signature:\n%s"), *Signature));
	if (!Actual.IsEmpty())
	{
		Lines.Add(FString::Printf(TEXT("\"%s\" has signature:\n%s"), *FunctionName, *Actual));
	}
	Lines.Add(FString::Printf(TEXT("Compatible functions: %s"), *SummarizeOptions(Compatible, TEXT("call ListCompatibleEventFunctions"))));
	Lines.Add(!Remedy.IsEmpty() ? Remedy : FString(TEXT(
		"To have a matching handler authored for you, call AddMatchingDelegateFunction, or AddMatchingDelegateEvent when the signature has no [output] or [return value] params.")));
	return FString::Join(Lines, TEXT("\n"));
}

void UBlueprintToolset::SetCreateEventFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName)
{
	const FScopedTransaction Transaction(LOCTEXT("SetCreateEventFunction", "Set Create Event Function"));
	BindCreateEventFunction(Node, FunctionName);
}

void UBlueprintToolset::BindCreateEventFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	TArray<FString> Compatible = ListCompatibleEventFunctions(Node);
	if (!Compatible.Contains(FunctionName))
	{
		UKismetSystemLibrary::RaiseScriptError(DelegateBindingError(Node, FunctionName));
		return;
	}
	UBlueprintEditorLibrary::SetCreateDelegateFunction(Node, FName(*FunctionName));
	if (UBlueprintEditorLibrary::GetCreateDelegateFunction(Node).IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to bind \"%s\" to the Create Event node."), *FunctionName));
	}
}

bool UBlueprintToolset::EnsureDelegateConnected(UEdGraphNode* Node)
{
	for (const FBlueprintGraphPin& Pin : ListPins(Node, EGPD_Output))
	{
		if (UBlueprintGraphPinLibrary::GetPinName(Pin) == FName(TEXT("OutputDelegate")))
		{
			if (!UBlueprintGraphPinLibrary::ListConnectedPins(Pin).IsEmpty())
			{
				return true;
			}
			break;
		}
	}
	UKismetSystemLibrary::RaiseScriptError(TEXT("Connect the OutputDelegate pin to a delegate input pin first."));
	return false;
}

bool UBlueprintToolset::EnsureDelegateSignatureResolved(UK2Node_CreateDelegate* Node)
{
	if (!GetDelegateSignature(Node).IsEmpty())
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(TEXT(
		"The delegate signature could not be read from the OutputDelegate pin. Check that it reaches a delegate input pin, and that the delegate it refers to still exists."));
	return false;
}

bool UBlueprintToolset::EnsureDelegateBindsHere(UK2Node_CreateDelegate* Node)
{
	if (UBlueprintEditorLibrary::DoesDelegateBindInOwningBlueprint(Node))
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(TEXT(
		"This Create Event node does not resolve against this Blueprint, so a handler authored here cannot implement it. Author the handler on the class wired to the node's self pin, or disconnect that pin to bind against this Blueprint. If this Blueprint has never been compiled, compile it and retry."));
	return false;
}

UEdGraph* UBlueprintToolset::AddMatchingDelegateFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName)
{
	const FScopedTransaction Transaction(LOCTEXT("AddMatchingDelegateFunction", "Add Matching Delegate Function"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return nullptr;
	}
	if (!EnsureDelegateConnected(Node) || !EnsureDelegateBindsHere(Node) || !EnsureDelegateSignatureResolved(Node))
	{
		return nullptr;
	}
	UBlueprint* Blueprint = BlueprintForNode(Node);
	if (!Blueprint) { return nullptr; }
	const FString Bound = GetCreateEventFunction(Node);
	const FString TargetName = !FunctionName.IsEmpty() ? FunctionName : Bound;
	if (!TargetName.IsEmpty())
	{
		UEdGraph* Existing = nullptr;
		for (UEdGraph* G : ListGraphs(Blueprint)) { if (G->GetName() == TargetName) { Existing = G; break; } }
		if (Existing)
		{
			if (!ListCompatibleEventFunctions(Node).Contains(TargetName))
			{
				UKismetSystemLibrary::RaiseScriptError(DelegateBindingError(Node, TargetName, FString::Printf(TEXT(
					"A graph named \"%s\" already exists and does not match, so this tool will not overwrite it. Pass a different function_name, or edit \"%s\" to match the required signature."),
					*TargetName, *TargetName)));
				return nullptr;
			}
			BindCreateEventFunction(Node, TargetName);
			return Existing;
		}
		if (FunctionName.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"This Create Event node is already bound to \"%s\", which is not a function graph of this Blueprint. Pass function_name to author one anyway."), *Bound));
			return nullptr;
		}
	}
	if (!CheckNameFits(FunctionName, TEXT("FunctionName")))
	{
		return nullptr;
	}
	UEdGraph* Graph = UBlueprintEditorLibrary::CreateMatchingFunctionForDelegate(Node, FName(*FunctionName));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Failed to create a matching function for the Create Event node. %sRequired signature:\n%s"),
			*NameInUseHint(FunctionName), *GetDelegateSignature(Node)));
		return nullptr;
	}
	return Graph;
}

UEdGraphNode* UBlueprintToolset::AddMatchingDelegateEvent(UK2Node_CreateDelegate* Node, const FString& EventName)
{
	const FScopedTransaction Transaction(LOCTEXT("AddMatchingDelegateEvent", "Add Matching Delegate Event"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return nullptr;
	}
	if (!EnsureDelegateConnected(Node) || !EnsureDelegateBindsHere(Node))
	{
		return nullptr;
	}
	UBlueprint* Blueprint = BlueprintForNode(Node);
	if (!Blueprint) { return nullptr; }
	UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
	if (!EventGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Blueprint %s has no event graph."), *Blueprint->GetName()));
		return nullptr;
	}
	if (!EnsureDelegateSignatureResolved(Node))
	{
		return nullptr;
	}
	const FString Signature = GetDelegateSignature(Node);
	if (!UBlueprintEditorLibrary::CanCreateMatchingEventForDelegate(Node))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"This delegate signature has params marked [output] or [return value], which only a function graph can implement. Call AddMatchingDelegateFunction instead. Required signature:\n%s"),
			*Signature));
		return nullptr;
	}
	const FString Bound = GetCreateEventFunction(Node);
	const FString TargetName = !EventName.IsEmpty() ? EventName : Bound;
	if (!TargetName.IsEmpty())
	{
		for (const FBlueprintFunctionInfo& E : ListEvents(Blueprint))
		{
			if (E.Name.ToString() == TargetName && E.bIsImplemented)
			{
				if (UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(EventGraph))
				{
					if (UK2Node_Event* Existing = Editor->FindEventNode(FName(*TargetName)))
					{
						if (!ListCompatibleEventFunctions(Node).Contains(TargetName))
						{
							UKismetSystemLibrary::RaiseScriptError(DelegateBindingError(Node, TargetName, FString::Printf(TEXT(
								"An event named \"%s\" already exists and does not match, so this tool will not overwrite it. Pass a different event_name, or edit \"%s\" to match the required signature."),
								*TargetName, *TargetName)));
							return nullptr;
						}
						BindCreateEventFunction(Node, TargetName);
						return Existing;
					}
				}
			}
		}
		if (EventName.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"This Create Event node is already bound to \"%s\", which is not an event of this Blueprint. Pass event_name to author one anyway."), *Bound));
			return nullptr;
		}
	}
	if (!CheckNameFits(EventName, TEXT("EventName")))
	{
		return nullptr;
	}
	UEdGraphNode* EventNode = UBlueprintEditorLibrary::CreateMatchingEventForDelegate(Node, FName(*EventName));
	if (!EventNode)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Failed to create a matching event for the Create Event node. %sRequired signature:\n%s"), *NameInUseHint(EventName), *Signature));
		return nullptr;
	}
	return EventNode;
}

FString UBlueprintToolset::GetDelegateSignature(UK2Node_CreateDelegate* Node)
{
	if (!Node) { return FString(); }
	return UBlueprintEditorLibrary::GetDelegateSignatureDescription(Node);
}

TArray<FString> UBlueprintToolset::ListCompatibleEventFunctions(UK2Node_CreateDelegate* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return {};
	}
	if (!EnsureDelegateConnected(Node))
	{
		return {};
	}
	TArray<FString> Result;
	for (const FName& N : UBlueprintEditorLibrary::ListCompatibleFunctionsForDelegate(Node)) { Result.Add(N.ToString()); }
	return Result;
}

// -------------------------------------------------------------------------
// Node queries
// -------------------------------------------------------------------------

TArray<UEdGraphNode*> UBlueprintToolset::FindNodes(UEdGraph* Graph, const FString& Title, UClass* NodeClass, bool bEntryPointsOnly)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return {};
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor) { return {}; }
	TArray<UK2Node*> AllNodes;
	Editor->ListAllNodes(AllNodes);
	const FString TitleLower = Title.ToLower();
	TArray<UEdGraphNode*> Results;
	for (UK2Node* Node : AllNodes)
	{
		if (!Node) { continue; }
		if (!TitleLower.IsEmpty() && !Node->GetNodeTitle(ENodeTitleType::ListView).ToString().ToLower().Contains(TitleLower))
		{
			continue;
		}
		if (NodeClass && !Node->GetClass()->IsChildOf(NodeClass))
		{
			continue;
		}
		if (bEntryPointsOnly)
		{
			const FBlueprintGraphPin ThenPin = UBlueprintEditorLibrary::FindThenPin(Node);
			const FBlueprintGraphPin ExecPin = UBlueprintEditorLibrary::FindExecutePin(Node);
			if (!(UBlueprintGraphPinLibrary::IsValid(ThenPin) && !UBlueprintGraphPinLibrary::IsValid(ExecPin)))
			{
				continue;
			}
		}
		Results.Add(Node);
	}
	return Results;
}

TArray<FBlueprintNodeInfo> UBlueprintToolset::GetConnectedSubgraph(UEdGraphNode* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return {};
	}
	TMap<FString, UEdGraphNode*> Visited;
	TArray<UEdGraphNode*> Queue { Node };
	while (!Queue.IsEmpty())
	{
		UEdGraphNode* Current = Queue.Pop();
		const FString Key = Current->GetPathName();
		if (Visited.Contains(Key)) { continue; }
		Visited.Add(Key, Current);
		TArray<FBlueprintGraphPin> AllPins = ListPins(Current, EGPD_Input);
		AllPins.Append(ListPins(Current, EGPD_Output));
		for (const FBlueprintGraphPin& Pin : AllPins)
		{
			for (const FBlueprintGraphPin& ConnectedPin : UBlueprintGraphPinLibrary::ListConnectedPins(Pin))
			{
				UEdGraphNode* Neighbor = UBlueprintGraphPinLibrary::GetOwningNode(ConnectedPin);
				if (Neighbor && !Visited.Contains(Neighbor->GetPathName()))
				{
					Queue.Add(Neighbor);
				}
			}
		}
	}
	TArray<FBlueprintNodeInfo> Result;
	for (const auto& Pair : Visited) { Result.Add(GetNodeInfo(Pair.Value)); }
	return Result;
}

// -------------------------------------------------------------------------
// Node pin probes and node references
// -------------------------------------------------------------------------

FBlueprintNodeInfo UBlueprintToolset::ProbeNodePins(UEdGraph* Graph, TFunctionRef<UEdGraphNode*()> Create)
{
	UBlueprint* Blueprint = Graph->GetTypedOuter<UBlueprint>();
	TOptional<UE::BlueprintToolsets::FBlueprintProbeScope> ProbeScope;
	if (Blueprint)
	{
		ProbeScope.Emplace(*Blueprint);
	}
	UEdGraphNode* Node = Create();
	if (!Node)
	{
		return {};
	}
	return GetNodeInfo(Node);
}

TArray<FBlueprintNodeReferenceMatch> UBlueprintToolset::FindNodeReferences(UEdGraph* Graph, const FString& Query, TOptional<TArray<FBlueprintPinID>> ContextPins)
{
	if (!RequirePaletteGraph(Graph))
	{
		return {};
	}
	if (Query.TrimStartAndEnd().IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Query must not be empty; pass part of a node's name, e.g. \"print string\"."));
		return {};
	}
	if (!ContextPins.IsSet() || ContextPins->IsEmpty())
	{
		return UE::BlueprintReferences::FindNodeReferences(*Graph, Query);
	}
	TArray<UEdGraphPin*> Pins;
	for (const FBlueprintPinID& PinId : *ContextPins)
	{
		UEdGraphPin* Pin = UBlueprintGraphPinLibrary::GetNativePinSafe(ResolvePin(PinId));
		if (!Pin)
		{
			return {};
		}
		const UEdGraphNode* OwningNode = Pin->GetOwningNode();
		if (!OwningNode || OwningNode->GetGraph() != Graph)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Context pin \"%s\" belongs to node %s, which is not in graph %s; pass pins from nodes in the graph being searched."),
				*Pin->GetName(), OwningNode ? *OwningNode->GetName() : TEXT("<none>"), *Graph->GetName()));
			return {};
		}
		Pins.Add(Pin);
	}
	return UE::BlueprintReferences::FindNodeReferences(*Graph, Query, Pins);
}

TArray<FBlueprintNodeReferenceMatch> UBlueprintToolset::FindReferencesForPaletteEntry(UEdGraph* Graph, const FString& MenuText)
{
	if (!RequirePaletteGraph(Graph))
	{
		return {};
	}
	return UE::BlueprintReferences::FindReferencesForPaletteEntry(*Graph, MenuText);
}

FBlueprintNodeInfo UBlueprintToolset::GetNodeTypePins(UEdGraph* Graph, const FString& Reference)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return {};
	}
	return ProbeNodePins(Graph, [Graph, &Reference]() { return CreateReferencedNode(Graph, Reference, FIntPoint::ZeroValue); });
}

TArray<FString> UBlueprintToolset::ListComponentEvents(UActorComponent* Component)
{
	if (!Component)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Component must not be null."));
		return {};
	}
	UBlueprint* Blueprint = UBlueprintEditorLibrary::GetBlueprintAsset(Component->GetOuter());
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s is not owned by a Blueprint."), *Component->GetName()));
		return {};
	}
	UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
	UBlueprintGraphEditor* Editor = EventGraph ? UBlueprintGraphEditor::GetGraphEditor(EventGraph) : nullptr;
	if (!Editor) { return {}; }
	TArray<FString> Result;
	for (const FName& N : Editor->ListComponentEvents(Component)) { Result.Add(N.ToString()); }
	return Result;
}

UEdGraphNode* UBlueprintToolset::AddComponentBoundEvent(UActorComponent* Component, const FString& EventName, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("AddComponentBoundEvent", "Add Component Bound Event"));
	if (!Component || !Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Component and Graph must not be null."));
		return nullptr;
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	UEdGraphNode* Node = Editor ? Editor->AddComponentBoundEventNode(Component, UE::GraphDsl::Names::FindExistingName(EventName)) : nullptr;
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to create bound event %s for %s."), *EventName, *Component->GetName()));
		return nullptr;
	}
	return Node;
}

// -------------------------------------------------------------------------
// Node creation, deletion, layout
// -------------------------------------------------------------------------

TArray<FString> UBlueprintToolset::ComponentVariableNames(UBlueprint* Blueprint)
{
	// Gathers every subobject (including inherited native components, which
	// ListMemberVariableNames does not report) via SubobjectDataSubsystem, taking each
	// non-actor entry's SCS variable name once per name.
	TArray<FString> Result;
	TSet<FString> Seen;
	USubobjectDataSubsystem* Subsystem = USubobjectDataSubsystem::Get();
	if (!Subsystem)
	{
		return Result;
	}
	TArray<FSubobjectDataHandle> Handles;
	Subsystem->K2_GatherSubobjectDataForBlueprint(Blueprint, Handles);
	for (const FSubobjectDataHandle& Handle : Handles)
	{
		const FSubobjectData* Data = Handle.GetData();
		if (!Data || USubobjectDataBlueprintFunctionLibrary::IsActor(*Data))
		{
			continue;
		}
		const FString Name = USubobjectDataBlueprintFunctionLibrary::GetVariableName(*Data).ToString();
		if (!Name.IsEmpty() && !Seen.Contains(Name))
		{
			Seen.Add(Name);
			Result.Add(Name);
		}
	}
	return Result;
}

TOptional<TArray<FString>> UBlueprintToolset::VariableNames(UBlueprint* Blueprint, EBlueprintVariableScope Scope, UEdGraph* Graph, bool bIncludeInherited)
{
	if (Scope == EBlueprintVariableScope::Local)
	{
		if (!Graph)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT(
				"list_variables with scope LOCAL needs the function graph whose local variables to list."));
			return {};
		}
		UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph);
		if (!Editor) { return {}; }
		TArray<FString> Result;
		Editor->ListLocalVariableNames(Result);
		return Result;
	}
	if (Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"list_variables with scope %s does not take a graph. Pass scope LOCAL to list the local variables of \"%s\"."),
			*ScopeName(Scope), *Graph->GetName()));
		return {};
	}
	if (Scope == EBlueprintVariableScope::Component)
	{
		return ComponentVariableNames(Blueprint);
	}
	TArray<FString> Result;
	UBlueprintEditorLibrary::ListMemberVariableNames(Blueprint, Result, bIncludeInherited);
	return Result;
}

FString UBlueprintToolset::CreateNodeRefusal(UEdGraph* Graph, const FString& Reference, const FString& LibraryError)
{
	const FString Trimmed = Reference.TrimStartAndEnd();
	if (LibraryError.Contains(GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString() + TEXT("("), ESearchCase::CaseSensitive))
	{
		return ToolsetSpelling(LibraryError);
	}
	const FString AddEventName = GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, AddEvent).ToString();
	const FString FindNodeReferencesName = GET_FUNCTION_NAME_CHECKED(UBlueprintToolset, FindNodeReferences).ToString();
	if (Trimmed.StartsWith(CustomEventPrefix, ESearchCase::CaseSensitive))
	{
		return FString::Printf(TEXT("Palette type ids are not accepted; \"%s\" is a custom event, so add it with %s, passing \"%s\"."),
			*Trimmed, *AddEventName, *Trimmed.Mid(EventPrefix.Len()));
	}
	if (Trimmed.StartsWith(EventPrefix, ESearchCase::CaseSensitive))
	{
		return FString::Printf(TEXT("Palette type ids are not accepted; \"%s\" is an event, so add it with %s, passing the event's name (for example \"ReceiveBeginPlay\") or the entry reference that %s returns."),
			*Trimmed, *AddEventName, *FindNodeReferencesName);
	}
	if (Trimmed.StartsWith(DispatcherPrefix, ESearchCase::CaseSensitive))
	{
		return FString::Printf(TEXT("Palette type ids are not accepted; \"%s\" is a dispatcher event, so add it with %s, passing the entry reference that %s returns for the dispatcher's event."),
			*Trimmed, *AddEventName, *FindNodeReferencesName);
	}
	if (Trimmed.StartsWith(TEXT("Timeline|"), ESearchCase::CaseSensitive))
	{
		return ToolsetSpelling(FString::Printf(TEXT("\"%s\" is a declaration; create it with %s."), *Trimmed, *GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddTimeline).ToString()));
	}
	if (Trimmed.StartsWith(TEXT("AddComponent|"), ESearchCase::CaseSensitive))
	{
		return ToolsetSpelling(FString::Printf(TEXT("\"%s\" is a declaration; create it with %s."), *Trimmed, *GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddComponentNode).ToString()));
	}
	if (Trimmed.StartsWith(VariablePrefix, ESearchCase::CaseSensitive))
	{
		FString Segment = Trimmed;
		int32 LastPipe;
		if (Trimmed.FindLastChar(TEXT('|'), LastPipe)) { Segment = Trimmed.Mid(LastPipe + 1); }
		const bool bIsSet = Segment.StartsWith(TEXT("Set"));
		const FString Name = (bIsSet || Segment.StartsWith(TEXT("Get"))) ? Segment.Mid(3) : TEXT("<Variable>");
		const FString Suggested = UE::BlueprintReferences::MakeReference(bIsSet ? UE::BlueprintReferences::EReferenceVerb::Set : UE::BlueprintReferences::EReferenceVerb::None,
			FString(UE::BlueprintReferences::SelfOwner) + UE::BlueprintReferences::MemberSeparator + Name);
		return FString::Printf(TEXT("Palette type ids are not accepted; spell a variable as a reference such as \"%s\"."), *Suggested);
	}
	if (Trimmed == ParentCallNode)
	{
		return FString::Printf(TEXT("Palette type ids are not accepted; call the parent function with \"%s%s%s\"."),
			UE::BlueprintReferences::ParentOwner, UE::BlueprintReferences::MemberSeparator, *Graph->GetName());
	}
	int32 PipeIndex = INDEX_NONE;
	if (Trimmed.FindChar(TEXT('|'), PipeIndex))
	{
		TArray<FString> Matches;
		for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindReferencesForPaletteEntry(*Graph, Trimmed))
		{
			Matches.AddUnique(Match.Reference);
		}
		if (!Matches.IsEmpty())
		{
			return FString::Printf(TEXT("Palette type ids are not accepted; matching references: %s"),
				*SummarizeOptions(Matches, FString::Printf(TEXT("call %s to search them"), *FindNodeReferencesName)));
		}
		// A palette id leads with a category; a member reference's owner holds a '.' or an asset path's '/' before any '|'.
		const FString Leading = Trimmed.Left(PipeIndex);
		if (PipeIndex > 0 && !Leading.Contains(UE::BlueprintReferences::MemberSeparator) && !Leading.Contains(UE::BlueprintReferences::AssetPathMark))
		{
			return FString::Printf(TEXT("No reference matches the palette id \"%s\"; use %s to find the node's reference. Read as a reference: %s"),
				*Trimmed, *FindNodeReferencesName, *ToolsetSpelling(LibraryError));
		}
	}
	return ToolsetSpelling(LibraryError);
}

UEdGraphNode* UBlueprintToolset::AddTimeline(UBlueprint* Blueprint, UEdGraph* Graph, const FString& Name)
{
	const FScopedTransaction Transaction(LOCTEXT("AddTimeline", "Add Timeline"));
	if (!Blueprint || !Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint and Graph must not be null."));
		return nullptr;
	}
	if (FBlueprintEditorUtils::FindBlueprintForGraph(Graph) != Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Graph \"%s\" is not a graph of %s; pass one of its event graphs."),
			*Graph->GetName(), *Blueprint->GetName()));
		return nullptr;
	}
	FString Error;
	UEdGraphNode* Node = UE::BlueprintReferences::AddTimeline(*Graph, Name.TrimStartAndEnd(), FVector2D::ZeroVector, Error);
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(ToolsetSpelling(Error));
		return nullptr;
	}
	return Node;
}

UEdGraphNode* UBlueprintToolset::CreateNode(UEdGraph* Graph, const FString& Reference, const FIntPoint& Pos)
{
	const FScopedTransaction Transaction(LOCTEXT("CreateNode", "Create Node"));
	return CreateReferencedNode(Graph, Reference, Pos);
}

UEdGraphNode* UBlueprintToolset::CreateReferencedNode(UEdGraph* Graph, const FString& Reference, const FIntPoint& Pos)
{
	if (!RequirePaletteGraph(Graph))
	{
		return nullptr;
	}
	// The library goes first: a family reference such as "InstancedStruct|<Function>" is shaped like a palette id.
	FString Error;
	UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D(Pos.X, Pos.Y), Error);
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(CreateNodeRefusal(Graph, Reference, Error));
		return nullptr;
	}
	// Some spawners snap Location to the editor grid; the tool places nodes exactly where asked.
	UBlueprintEditorLibrary::SetNodePos(Node, Pos);
	return Node;
}

void UBlueprintToolset::DeleteNode(UEdGraphNode* Node)
{
	const FScopedTransaction Transaction(LOCTEXT("DeleteNode", "Delete Node"));
	UK2Node* K2Node = Cast<UK2Node>(Node);
	if (!K2Node)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Node %s is not a valid node."), *NodeTitleString(Node)));
		return;
	}
	UEdGraph* Graph = Node->GetGraph();
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not create graph editor for graph: %s"), Graph ? *Graph->GetName() : TEXT("")));
		return;
	}
	TArray<UK2Node*> ToRemove { K2Node };
	Editor->RemoveNodes(ToRemove);
}

FBlueprintPinID UBlueprintToolset::AddNodePin(UEdGraphNode* Node)
{
	const FScopedTransaction Transaction(LOCTEXT("AddNodePin", "Add Node Pin"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return FBlueprintPinID();
	}
	UEdGraph* Graph = Node->GetGraph();
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not get graph editor for node: %s"), *NodeTitleString(Node)));
		return FBlueprintPinID();
	}
	TSet<FName> PinsBefore;
	for (const FBlueprintGraphPin& P : ListPins(Node, EGPD_Input)) { PinsBefore.Add(UBlueprintGraphPinLibrary::GetPinName(P)); }
	for (const FBlueprintGraphPin& P : ListPins(Node, EGPD_Output)) { PinsBefore.Add(UBlueprintGraphPinLibrary::GetPinName(P)); }
	if (!Editor->AddNodePin(Node))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Node \"%s\" does not support adding pins."), *NodeTitleString(Node)));
		return FBlueprintPinID();
	}
	TArray<FBlueprintGraphPin> AllPins = ListPins(Node, EGPD_Input);
	AllPins.Append(ListPins(Node, EGPD_Output));
	for (const FBlueprintGraphPin& P : AllPins)
	{
		if (!PinsBefore.Contains(UBlueprintGraphPinLibrary::GetPinName(P)))
		{
			return PinToId(P);
		}
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("add_node_pin succeeded but no new pin found on node \"%s\""), *NodeTitleString(Node)));
	return FBlueprintPinID();
}

void UBlueprintToolset::RemoveNodePin(UEdGraphNode* Node, const FBlueprintPinID& Pin)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveNodePin", "Remove Node Pin"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	UEdGraph* Graph = Node->GetGraph();
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not get graph editor for node: %s"), *NodeTitleString(Node)));
		return;
	}
	FBlueprintGraphPin Resolved = ResolvePin(Pin);
	if (!Editor->RemoveNodePin(Node, Resolved))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Could not remove pin from node \"%s\" -- node type may not support removal, or minimum pin count reached."), *NodeTitleString(Node)));
	}
}

void UBlueprintToolset::RetargetNodeClass(UEdGraphNode* Node, UClass* OldClass, UClass* NewClass)
{
	const FScopedTransaction Transaction(LOCTEXT("RetargetNodeClass", "Retarget Node Class"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	UEdGraph* Graph = Node->GetGraph();
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Could not get graph editor."));
		return;
	}
	if (!Editor->RetargetNodeClass(Node, OldClass, NewClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Could not retarget %s: node type is unsupported or does not reference old_class."), *Node->GetClass()->GetName()));
	}
}

void UBlueprintToolset::SetNodePosition(UEdGraphNode* Node, const FIntPoint& Pos)
{
	const FScopedTransaction Transaction(LOCTEXT("SetNodePosition", "Set Node Position"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	UBlueprintEditorLibrary::SetNodePos(Node, Pos);
	if (UBlueprintEditorLibrary::GetNodePos(Node) != Pos)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to set position of node %s to (%d, %d)."), *NodeTitleString(Node), Pos.X, Pos.Y));
	}
}

void UBlueprintToolset::ArrangeGraphLayered(UEdGraph* Graph, TOptional<TArray<UEdGraphNode*>> PinnedNodes, UEdGraphNode* RestrictToIslandOf)
{
	const FScopedTransaction Transaction(LOCTEXT("ArrangeGraphLayered", "Arrange Graph Layered"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return;
	}
	TArray<UEdGraphNode*> Entries;
	for (UEdGraphNode* Node : FindNodes(Graph))
	{
		bool bHasExecOutput = false;
		bool bHasExecInput = false;
		TArray<FBlueprintGraphPin> AllPins = ListPins(Node, EGPD_Input);
		AllPins.Append(ListPins(Node, EGPD_Output));
		for (const FBlueprintGraphPin& Pin : AllPins)
		{
			if (UBlueprintGraphPinLibrary::GetPinType(Pin).PinCategory != UEdGraphSchema_K2::PC_Exec) { continue; }
			if (UBlueprintGraphPinLibrary::GetPinDirection(Pin) == EGPD_Output) { bHasExecOutput = true; }
			else { bHasExecInput = true; break; }
		}
		if (bHasExecOutput && !bHasExecInput) { Entries.Add(Node); }
	}
	TArray<FString> PinnedPaths;
	const TArray<UEdGraphNode*> PinnedNodesArray = PinnedNodes.Get(TArray<UEdGraphNode*>());
	for (UEdGraphNode* Node : PinnedNodesArray)
	{
		if (Node) { PinnedPaths.Add(Node->GetPathName()); }
	}
	const FString Error = UEditorToolsetBlueprintLayoutLibrary::ArrangeGraphLayered(Graph, Entries, PinnedPaths, RestrictToIslandOf);
	if (!Error.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not arrange the graph: %s"), *Error));
	}
}

void UBlueprintToolset::ArrangeNodes(UEdGraph* Graph, const TArray<UEdGraphNode*>& Nodes)
{
	const FScopedTransaction Transaction(LOCTEXT("ArrangeNodes", "Arrange Nodes"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return;
	}
	if (Nodes.Num() <= 1)
	{
		return;
	}
	const TSet<UEdGraphNode*> ToArrange(Nodes);
	TArray<UEdGraphNode*> Pinned;
	for (UEdGraphNode* Node : FindNodes(Graph))
	{
		if (!ToArrange.Contains(Node))
		{
			Pinned.Add(Node);
		}
	}

	// A selection disconnected from every other node has no anchor to place it near, so the layout
	// engine plants it at a fresh band position instead of near its current one. Re-anchor the
	// result to Nodes[0]'s original position afterward in that case, preserving the relative
	// layout just computed for the rest of the selection.
	TOptional<FIntPoint> OriginalAnchor;
	if (!Pinned.IsEmpty() && !Nodes.ContainsByPredicate([&ToArrange](UEdGraphNode* Node)
		{
			TArray<FBlueprintGraphPin> AllPins = ListPins(Node, EGPD_Input);
			AllPins.Append(ListPins(Node, EGPD_Output));
			for (const FBlueprintGraphPin& Pin : AllPins)
			{
				for (const FBlueprintGraphPin& Connected : UBlueprintGraphPinLibrary::ListConnectedPins(Pin))
				{
					if (!ToArrange.Contains(UBlueprintGraphPinLibrary::GetOwningNode(Connected)))
					{
						return true;
					}
				}
			}
			return false;
		}))
	{
		OriginalAnchor = GetNodeInfo(Nodes[0]).Position;
	}

	ArrangeGraphLayered(Graph, TOptional<TArray<UEdGraphNode*>>(MoveTemp(Pinned)), nullptr);

	if (OriginalAnchor.IsSet())
	{
		const FIntPoint Offset = OriginalAnchor.GetValue() - GetNodeInfo(Nodes[0]).Position;
		for (UEdGraphNode* Node : Nodes)
		{
			SetNodePosition(Node, GetNodeInfo(Node).Position + Offset);
		}
	}
}

// -------------------------------------------------------------------------
// Comment boxes
// -------------------------------------------------------------------------

UEdGraphNode_Comment* UBlueprintToolset::AddCommentBox(UEdGraph* Graph, const FString& CommentText, TOptional<TArray<UEdGraphNode*>> Nodes, TOptional<FBox2D> Rect, int32 Padding)
{
	const FScopedTransaction Transaction(LOCTEXT("AddCommentBox", "Add Comment Box"));
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return nullptr;
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Could not get graph editor."));
		return nullptr;
	}
	UEdGraphNode_Comment* Comment = nullptr;
	const TArray<UEdGraphNode*> NodeArray = Nodes.Get(TArray<UEdGraphNode*>());
	if (!NodeArray.IsEmpty())
	{
		TArray<UK2Node*> K2Nodes;
		for (UEdGraphNode* Node : NodeArray)
		{
			if (UK2Node* K2Node = Cast<UK2Node>(Node)) { K2Nodes.Add(K2Node); }
		}
		Comment = Editor->AddCommentToNodes(CommentText, K2Nodes, Padding);
	}
	else
	{
		if (!Rect.IsSet())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("add_comment_box needs either nodes to wrap or a rect for a standalone box"));
			return nullptr;
		}
		const FBox2D& R = Rect.GetValue();
		const double Width = R.Max.X - R.Min.X;
		const double Height = R.Max.Y - R.Min.Y;
		const FVector2D Size(Width > 0 ? Width : 400.0, Height > 0 ? Height : 200.0);
		Comment = Editor->AddCommentNode(CommentText, FVector2D(R.Min.X, R.Min.Y), Size);
	}
	if (!Comment)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to create comment box"));
	}
	return Comment;
}

TArray<UEdGraphNode*> UBlueprintToolset::GetNodesInCommentBox(UEdGraphNode_Comment* CommentBox)
{
	if (!CommentBox)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CommentBox must not be null."));
		return {};
	}
	TArray<UEdGraphNode*> Result;
	for (UK2Node* Node : UBlueprintEditorLibrary::GetNodesInComment(CommentBox)) { Result.Add(Node); }
	// Registered membership is runtime editor state, empty until an editor touches the box, so the box's bounds stand in as the DSL reads them.
	const UEdGraph* Graph = CommentBox->GetGraph();
	if (Result.IsEmpty() && CommentBox->GetNodesUnderComment().IsEmpty() && Graph)
	{
		Result = UE::GraphDsl::BlueprintDsl::NodesInBoxRect(CommentBox, ObjectPtrDecay(Graph->Nodes),
			[](const UEdGraphNode* Node) { return !Node || Node->IsA<UEdGraphNode_Comment>(); });
	}
	return Result;
}

TArray<UEdGraphNode_Comment*> UBlueprintToolset::ListCommentBoxes(UEdGraph* Graph)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Graph must not be null."));
		return {};
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph);
	return Editor ? Editor->ListCommentNodes() : TArray<UEdGraphNode_Comment*>();
}

void UBlueprintToolset::RemoveCommentBox(UEdGraphNode_Comment* CommentBox)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveCommentBox", "Remove Comment Box"));
	if (!CommentBox)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CommentBox must not be null."));
		return;
	}
	UEdGraph* Graph = CommentBox->GetGraph();
	if (UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Graph))
	{
		Editor->RemoveCommentNode(CommentBox);
	}
}

FString UBlueprintToolset::GetCommentBoxText(UEdGraphNode_Comment* CommentBox)
{
	if (!CommentBox)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CommentBox must not be null."));
		return FString();
	}
	return UBlueprintEditorLibrary::GetCommentText(CommentBox);
}

void UBlueprintToolset::SetCommentBoxText(UEdGraphNode_Comment* CommentBox, const FString& Text)
{
	const FScopedTransaction Transaction(LOCTEXT("SetCommentBoxText", "Set Comment Box Text"));
	if (!CommentBox)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CommentBox must not be null."));
		return;
	}
	UBlueprintEditorLibrary::SetCommentText(CommentBox, Text);
}

// -------------------------------------------------------------------------
// Node notes
// -------------------------------------------------------------------------

FString UBlueprintToolset::GetNodeNote(UEdGraphNode* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return FString();
	}
	if (!RejectCommentBox(Node, TEXT("get_node_note"), TEXT("get_comment_box_text")))
	{
		return FString();
	}
	return UBlueprintEditorLibrary::GetNodeComment(Node);
}

void UBlueprintToolset::SetNodeNote(UEdGraphNode* Node, const FString& Text)
{
	const FScopedTransaction Transaction(LOCTEXT("SetNodeNote", "Set Node Note"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	if (!RejectCommentBox(Node, TEXT("set_node_note"), TEXT("set_comment_box_text")))
	{
		return;
	}
	UBlueprintEditorLibrary::SetNodeComment(Node, Text);
}

bool UBlueprintToolset::IsNodeNotePinned(UEdGraphNode* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return false;
	}
	if (!RejectCommentBox(Node, TEXT("is_node_note_pinned")))
	{
		return false;
	}
	return UBlueprintEditorLibrary::IsNodeCommentPinned(Node);
}

void UBlueprintToolset::SetNodeNotePinned(UEdGraphNode* Node, bool bPinned)
{
	const FScopedTransaction Transaction(LOCTEXT("SetNodeNotePinned", "Set Node Note Pinned"));
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Node must not be null."));
		return;
	}
	if (!RejectCommentBox(Node, TEXT("set_node_note_pinned")))
	{
		return;
	}
	UBlueprintEditorLibrary::SetNodeCommentPinned(Node, bPinned);
}

// -------------------------------------------------------------------------
// Pins
// -------------------------------------------------------------------------

void UBlueprintToolset::ConnectPins(const FBlueprintPinID& OutputPin, const FBlueprintPinID& InputPin)
{
	const FScopedTransaction Transaction(LOCTEXT("ConnectPins", "Connect Pins"));
	FBlueprintGraphPin Out = ResolvePin(OutputPin);
	FBlueprintGraphPin In = ResolvePin(InputPin);
	if (UBlueprintGraphPinLibrary::TryCreateConnection(Out, In))
	{
		return;
	}
	UEdGraphNode* OutNode = UBlueprintGraphPinLibrary::GetOwningNode(Out);
	UEdGraphNode* InNode = UBlueprintGraphPinLibrary::GetOwningNode(In);
	const auto ObjectClass = [](const FBlueprintGraphPin& Pin) -> const UClass*
	{
		const FEdGraphPinType Type = UBlueprintGraphPinLibrary::GetPinType(Pin);
		const bool bObject = Type.PinCategory == UEdGraphSchema_K2::PC_Object || Type.PinCategory == UEdGraphSchema_K2::PC_Interface;
		return bObject && !Type.IsContainer() ? Cast<UClass>(Type.PinSubCategoryObject.Get()) : nullptr;
	};
	const UClass* Produced = ObjectClass(Out);
	const UClass* Needed = ObjectClass(In);
	if (Produced && Needed && Needed != Produced && Needed->IsChildOf(Produced))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not connect \"%s\".%s to \"%s\".%s: the input needs a %s, a subclass of the output's class. ")
			TEXT("Insert a cast between them: CreateNode with the reference \"%s\", then connect the output to its Object input and its typed output to the input."),
			*NodeTitleString(OutNode), *PinLabel(Out, OutputPin), *NodeTitleString(InNode), *PinLabel(In, InputPin), *UE::BlueprintReferences::GetTypeReference(*Needed),
			*UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Cast, UE::BlueprintReferences::GetTypeReference(*Needed))));
		return;
	}
	const bool bOutIsExec = UBlueprintGraphPinLibrary::GetPinType(Out).PinCategory == UEdGraphSchema_K2::PC_Exec;
	const bool bInIsExec = UBlueprintGraphPinLibrary::GetPinType(In).PinCategory == UEdGraphSchema_K2::PC_Exec;
	FString Reason;
	if (bOutIsExec != bInIsExec)
	{
		Reason = TEXT("One pin carries execution flow and the other carries data; execution pins connect only to execution pins, and data pins only to data pins.");
	}
	else
	{
		Reason = TEXT("The pins exist but cannot be connected: their types are incompatible, or both pins are the same direction (a connection needs one output and one input).");
	}
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("Could not connect \"%s\".%s to \"%s\".%s. %s"),
		*NodeTitleString(OutNode), *PinLabel(Out, OutputPin), *NodeTitleString(InNode), *PinLabel(In, InputPin), *Reason));
	Lines.Add(FString::Printf(TEXT("Pins on \"%s\": %s"), *NodeTitleString(OutNode), *DescribeNodePins(OutNode, &OutputPin)));
	if (InNode != OutNode)
	{
		Lines.Add(FString::Printf(TEXT("Pins on \"%s\": %s"), *NodeTitleString(InNode), *DescribeNodePins(InNode, &InputPin)));
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Join(Lines, TEXT("\n")));
}

void UBlueprintToolset::DisconnectPins(const FBlueprintPinID& OutputPin, const FBlueprintPinID& InputPin)
{
	const FScopedTransaction Transaction(LOCTEXT("DisconnectPins", "Disconnect Pins"));
	FBlueprintGraphPin Out = ResolvePin(OutputPin);
	FBlueprintGraphPin In = ResolvePin(InputPin);
	bool bConnected = false;
	for (const FBlueprintGraphPin& Connected : UBlueprintGraphPinLibrary::ListConnectedPins(Out))
	{
		if (UBlueprintGraphPinLibrary::IsSameNativePin(Connected, In)) { bConnected = true; break; }
	}
	if (!bConnected)
	{
		UEdGraphNode* OutNode = UBlueprintGraphPinLibrary::GetOwningNode(Out);
		UEdGraphNode* InNode = UBlueprintGraphPinLibrary::GetOwningNode(In);
		TArray<FString> Lines;
		Lines.Add(FString::Printf(TEXT("\"%s\".%s and \"%s\".%s are not connected."),
			*NodeTitleString(OutNode), *PinLabel(Out, OutputPin), *NodeTitleString(InNode), *PinLabel(In, InputPin)));
		Lines.Add(FString::Printf(TEXT("Connections on \"%s\": %s"), *NodeTitleString(OutNode), *DescribeNodeConnections(OutNode, &OutputPin)));
		if (InNode != OutNode)
		{
			Lines.Add(FString::Printf(TEXT("Connections on \"%s\": %s"), *NodeTitleString(InNode), *DescribeNodeConnections(InNode, &InputPin)));
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Join(Lines, TEXT("\n")));
		return;
	}
	UBlueprintGraphPinLibrary::BreakSinglePinLink(Out, In);
}

void UBlueprintToolset::SetPinValue(const FBlueprintPinID& Pin, const FString& Value)
{
	const FScopedTransaction Transaction(LOCTEXT("SetPinValue", "Set Pin Value"));
	FBlueprintGraphPin P = ResolvePin(Pin);
	if (!UBlueprintGraphPinLibrary::SetPinValue(P, Value))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Could not set value \"%s\" on pin %s."), *Value, *UBlueprintGraphPinLibrary::GetPinName(P).ToString()));
	}
}

FString UBlueprintToolset::GetPinValue(const FBlueprintPinID& Pin)
{
	return UBlueprintGraphPinLibrary::GetPinValue(ResolvePin(Pin));
}

// -------------------------------------------------------------------------
// Parent class / interfaces
// -------------------------------------------------------------------------

UClass* UBlueprintToolset::GetParent(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	return UBlueprintEditorLibrary::GetBlueprintParentClass(Blueprint);
}

void UBlueprintToolset::SetParent(UBlueprint* Blueprint, UClass* ParentClass)
{
	const FScopedTransaction Transaction(LOCTEXT("SetParent", "Set Parent"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (ParentClass && !Blueprint->ParentClass && !UBlueprintEditorLibrary::GetLastNativeParentClass(Blueprint))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s cannot be reparented: its parent class is missing and the native class it derives from is unknown, so a compatible parent cannot be determined. Restore the missing parent class, or recreate the Blueprint with Create."),
			*Blueprint->GetName()));
		return;
	}
	if (!UBlueprintEditorLibrary::CanReparentBlueprint(Blueprint, ParentClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is not a valid parent for %s. A parent must be compatible with the Blueprint type (Actor, component, anim, etc.) and be a non-interface, non-deprecated base class."),
			ParentClass ? *ParentClass->GetName() : TEXT("null"), *Blueprint->GetName()));
		return;
	}
	UBlueprintEditorLibrary::ReparentBlueprint(Blueprint, ParentClass);
}

void UBlueprintToolset::AddInterface(UBlueprint* Blueprint, UClass* InterfaceClass)
{
	const FScopedTransaction Transaction(LOCTEXT("AddInterface", "Add Interface"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!InterfaceClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("InterfaceClass must not be null."));
		return;
	}
	if (ListInterfaces(Blueprint, false).Contains(InterfaceClass))
	{
		return;
	}
	if (!AssertInterfaceImplementable(Blueprint, InterfaceClass))
	{
		return;
	}
	if (!UBlueprintEditorLibrary::ImplementInterface(Blueprint, InterfaceClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The editor refused to implement interface \"%s\" on %s."),
			*InterfaceClass->GetName(), *Blueprint->GetName()));
		return;
	}
	// The editor renames a graph that is in the way of an interface function instead of refusing.
	const FBPInterfaceDescription* Added = Blueprint->ImplementedInterfaces.FindByPredicate(
		[InterfaceClass](const FBPInterfaceDescription& Description) { return Description.Interface == InterfaceClass; });
	TArray<FString> Renamed;
	if (Added)
	{
		for (const UEdGraph* Graph : Added->Graphs)
		{
			const UFunction* Function = Graph ? FindUField<UFunction>(InterfaceClass, Graph->GetFName()) : nullptr;
			if (Graph && !Function)
			{
				Renamed.Add(Graph->GetName());
			}
		}
	}
	if (!Renamed.IsEmpty())
	{
		UBlueprintEditorLibrary::RemoveImplementedInterface(Blueprint, InterfaceClass, false);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Implementing interface \"%s\" on %s produced renamed graphs (%s), so the interface was not added. Rename or remove the members that hold its function names, then call AddInterface again."),
			*InterfaceClass->GetName(), *Blueprint->GetName(), *FString::Join(Renamed, TEXT(", "))));
		return;
	}
}

bool UBlueprintToolset::AssertInterfaceImplementable(UBlueprint* Blueprint, UClass* InterfaceClass)
{
	if (!InterfaceClass->HasAnyClassFlags(CLASS_Interface))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s is not an interface. Pass an interface class, such as a Blueprint Interface's generated class."), *InterfaceClass->GetName()));
		return false;
	}
	if (!FKismetEditorUtilities::IsClassABlueprintImplementableInterface(InterfaceClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Interface \"%s\" cannot be implemented in a Blueprint: it is marked CannotImplementInterfaceInBlueprint or declares no Blueprint events. Implement it in C++ on the parent class instead."),
			*InterfaceClass->GetName()));
		return false;
	}
	if (!FKismetEditorUtilities::CanBlueprintImplementInterface(Blueprint, InterfaceClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Parent class %s of %s prohibits interface \"%s\"."),
			Blueprint->ParentClass ? *Blueprint->ParentClass->GetName() : TEXT("(missing)"), *Blueprint->GetName(), *InterfaceClass->GetName()));
		return false;
	}
	if (ListInterfaces(Blueprint, true).Contains(InterfaceClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Interface \"%s\" is already implemented by a parent class of %s. Override its functions with AddFunctionGraph or AddEvent instead."),
			*InterfaceClass->GetName(), *Blueprint->GetName()));
		return false;
	}

	TArray<FString> Conflicts;
	bool bHasAnimFunction = false;
	for (TFieldIterator<UFunction> It(InterfaceClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		const bool bIsAnimFunction = Function->HasMetaData(FBlueprintMetadata::MD_AnimBlueprintFunction);
		bHasAnimFunction |= bIsAnimFunction;
		const bool bBecomesGraph = bIsAnimFunction
			|| (UEdGraphSchema_K2::CanKismetOverrideFunction(Function) && !UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(Function));
		if (!bBecomesGraph)
		{
			continue;
		}
		const FName FunctionName = Function->GetFName();
		const UClass* InheritedOwner = nullptr;
		if (Blueprint->ParentClass)
		{
			if (const UFunction* InheritedFunction = Blueprint->ParentClass->FindFunctionByName(FunctionName))
			{
				InheritedOwner = InheritedFunction->GetOwnerClass();
			}
			else if (const FProperty* InheritedProperty = FindFProperty<FProperty>(Blueprint->ParentClass, FunctionName))
			{
				InheritedOwner = InheritedProperty->GetOwnerClass();
			}
		}
		if (FindObject<UEdGraph>(Blueprint, *FunctionName.ToString()))
		{
			Conflicts.Add(FString::Printf(TEXT("%s (a graph)"), *FunctionName.ToString()));
		}
		else if (FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, FunctionName) != INDEX_NONE)
		{
			Conflicts.Add(FString::Printf(TEXT("%s (a member variable)"), *FunctionName.ToString()));
		}
		else if (InheritedOwner)
		{
			Conflicts.Add(FString::Printf(TEXT("%s (inherited from %s)"), *FunctionName.ToString(), *InheritedOwner->GetName()));
		}
		else if (FKismetNameValidator(Blueprint).IsValid(FunctionName) != EValidatorResult::Ok)
		{
			Conflicts.Add(FString::Printf(TEXT("%s (another member)"), *FunctionName.ToString()));
		}
	}
	if (bHasAnimFunction && !Blueprint->IsA<UAnimBlueprint>())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Interface \"%s\" declares animation graph functions, which only an Animation Blueprint can implement; %s is not one."),
			*InterfaceClass->GetName(), *Blueprint->GetName()));
		return false;
	}
	if (!Conflicts.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Cannot implement interface \"%s\" on %s: its function names are already used by %s. Rename or remove those members, then call AddInterface again."),
			*InterfaceClass->GetName(), *Blueprint->GetName(), *FString::Join(Conflicts, TEXT(", "))));
		return false;
	}
	return true;
}

void UBlueprintToolset::RemoveInterface(UBlueprint* Blueprint, UClass* InterfaceClass, bool bPreserveFunctions)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveInterface", "Remove Interface"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!UBlueprintEditorLibrary::RemoveImplementedInterface(Blueprint, InterfaceClass, bPreserveFunctions))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s does not implement interface \"%s\"."),
			*Blueprint->GetName(), InterfaceClass ? *InterfaceClass->GetName() : TEXT("null")));
		return;
	}
}

TArray<UClass*> UBlueprintToolset::ListInterfaces(UBlueprint* Blueprint, bool bIncludeInherited)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	return UBlueprintEditorLibrary::ListImplementedInterfaces(Blueprint, bIncludeInherited);
}

// -------------------------------------------------------------------------
// Variables
// -------------------------------------------------------------------------

UObject* UBlueprintToolset::ResolveEnumOrStruct(const FString& TypeName)
{
	if (TypeName.StartsWith(TEXT("/")))
	{
		UObject* Obj = StaticLoadObject(UObject::StaticClass(), nullptr, *TypeName);
		if (Cast<UEnum>(Obj) || Cast<UScriptStruct>(Obj)) { return Obj; }
		return nullptr;
	}
	if (UEnum* Enum = FindFirstObject<UEnum>(*TypeName)) { return Enum; }
	if (UScriptStruct* Struct = FindFirstObject<UScriptStruct>(*TypeName)) { return Struct; }

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	for (const TCHAR* ClassName : { TEXT("UserDefinedEnum"), TEXT("UserDefinedStruct") })
	{
		const FTopLevelAssetPath ClassPath(TEXT("/Script/Engine"), ClassName);
		TArray<FAssetData> Assets;
		Registry.GetAssetsByClass(ClassPath, Assets, false);
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetName.ToString() == TypeName)
			{
				UObject* Loaded = Asset.GetAsset();
				if (Cast<UEnum>(Loaded) || Cast<UScriptStruct>(Loaded)) { return Loaded; }
			}
		}
	}
	return nullptr;
}

TOptional<FEdGraphPinType> UBlueprintToolset::MakeVariableType(const FString& TypeName, TOptional<EBlueprintContainerType> ContainerType, bool bForParam)
{
	const auto RefuseByRef = [&TypeName, bForParam]()
	{
		UKismetSystemLibrary::RaiseScriptError(bForParam
			? FString::Printf(TEXT("Type \"%s\" ends in \" (by ref)\". Spell the type without it, and set Options.bPassByReference to pass the param by reference."), *TypeName)
			: FString::Printf(TEXT("Type \"%s\" ends in \" (by ref)\", which a variable cannot be. Spell the type without it."), *TypeName));
	};

	// Recognised before either parsing path, so a shorthand that only the fallback reads, such as "int (by ref)", is refused the same way as type words.
	if (TypeName.EndsWith(TEXT(" (by ref)"), ESearchCase::IgnoreCase))
	{
		RefuseByRef();
		return {};
	}

	FEdGraphPinType Read;
	FString WordingError;
	if (UE::BlueprintReferences::PinTypeFromText(TypeName, Read, WordingError))
	{
		if (Read.bIsReference)
		{
			RefuseByRef();
			return {};
		}
		if (Read.IsContainer() && ContainerType.IsSet())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Type \"%s\" already names a container, and Options.ContainerType asks for another. Leave ContainerType unset, or spell only the element type."),
				*TypeName));
			return {};
		}
		const FString Refusal = FindVariableTypeRefusal(Read, TypeName);
		if (!Refusal.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(Refusal);
			return {};
		}
		return Read;
	}

	FString Normalized = TypeName.ToLower();
	if (Normalized == TEXT("float")) { Normalized = TEXT("real"); }

	static const TSet<FString> BasicTypes = { TEXT("bool"), TEXT("int"), TEXT("byte"), TEXT("real"), TEXT("name"), TEXT("string"), TEXT("text") };
	if (BasicTypes.Contains(Normalized))
	{
		return UBlueprintEditorLibrary::GetBasicTypeByName(FName(*Normalized));
	}

	if (Normalized == TEXT("vector")) { return UBlueprintEditorLibrary::GetStructType(TBaseStructure<FVector>::Get()); }
	if (Normalized == TEXT("rotator")) { return UBlueprintEditorLibrary::GetStructType(TBaseStructure<FRotator>::Get()); }
	if (Normalized == TEXT("transform")) { return UBlueprintEditorLibrary::GetStructType(TBaseStructure<FTransform>::Get()); }
	if (Normalized == TEXT("vector2d")) { return UBlueprintEditorLibrary::GetStructType(TBaseStructure<FVector2D>::Get()); }
	if (Normalized == TEXT("linearcolor")) { return UBlueprintEditorLibrary::GetStructType(TBaseStructure<FLinearColor>::Get()); }

	if (!CheckNameFits(TypeName, TEXT("TypeName")))
	{
		return {};
	}
	UObject* Resolved = ResolveEnumOrStruct(TypeName);
	if (Resolved)
	{
		FEdGraphPinType PinType = Cast<UEnum>(Resolved)
			? UBlueprintEditorLibrary::GetEnumType(Cast<UEnum>(Resolved))
			: UBlueprintEditorLibrary::GetStructType(Cast<UScriptStruct>(Resolved));
		if (PinType.PinSubCategoryObject.Get() == Resolved)
		{
			return PinType;
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Type \"%s\" resolves to %s but is not usable as a Blueprint variable type (it is not marked BlueprintType)."),
			*TypeName, *Resolved->GetName()));
		return {};
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
		"Unknown type \"%s\". Spell a type as the Blueprint editor words it, such as \"Integer\", \"Float\", \"Boolean\", \"String\", \"Vector Structure\", "
		"\"Actor Object Reference\", \"Pawn Class Reference\", \"Actor Soft Object Reference\", \"Array of Integer\" or \"Map of Name to Float\"; "
		"a native class, struct or enum by its native name, such as \"SceneComponent Object Reference\", and an asset by its /Package/Asset path. "
		"The shorthands bool, int, float, byte, name, string, text, Vector, Rotator, Transform, Vector2D and LinearColor, and the name or object path "
		"of a UEnum or UScriptStruct, are also accepted. Reading it as type words: %s"),
		*TypeName, *WordingError));
	return {};
}

bool UBlueprintToolset::AssertVariableExists(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph)
{
	TOptional<TArray<FString>> NamesOpt = VariableNames(Blueprint, Graph ? EBlueprintVariableScope::Local : EBlueprintVariableScope::Member, Graph);
	if (!NamesOpt.IsSet())
	{
		// VariableNames already raised (e.g. an invalid non-function Graph); stop instead of
		// building a second, misleading "not found" message on top of a fake empty result.
		return false;
	}
	const TArray<FString>& Names = NamesOpt.GetValue();
	if (Names.Contains(VariableName))
	{
		return true;
	}
	TArray<FString> Sorted = Names;
	Sorted.Sort();
	SortStringsClosestTo(Sorted, VariableName);
	const FString Scope = Graph ? FString::Printf(TEXT("graph \"%s\""), *Graph->GetName()) : FString::Printf(TEXT("\"%s\""), *Blueprint->GetName());
	const FString HowToList = Graph ? TEXT("call ListVariables") : TEXT("call ListVariables and ListEventDispatchers");
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Variable \"%s\" not found in %s. Available variables: %s"),
		*VariableName, *Scope, *SummarizeOptions(Sorted, HowToList)));
	return false;
}

bool UBlueprintToolset::VariableCollision(UBlueprint* Blueprint, const FString& Name, const FEdGraphPinType& RequestedType, UEdGraph* Graph, bool& bOutRaised)
{
	bOutRaised = false;
	TOptional<TArray<FString>> NamesOpt = VariableNames(Blueprint, Graph ? EBlueprintVariableScope::Local : EBlueprintVariableScope::Member, Graph);
	if (!NamesOpt.IsSet())
	{
		// VariableNames already raised (e.g. an invalid non-function Graph); surface that as
		// "already raised" so AddVariableWithType stops instead of calling FunctionGraphEditor
		// again and producing a second, redundant raise for the same problem.
		bOutRaised = true;
		return false;
	}
	const TArray<FString>& Names = NamesOpt.GetValue();
	if (!Names.Contains(Name))
	{
		return false;
	}
	TOptional<FEdGraphPinType> ExistingType;
	if (Graph)
	{
		if (UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph))
		{
			ExistingType = Editor->GetLocalVariableType(Name);
		}
	}
	else
	{
		ExistingType = UBlueprintEditorLibrary::GetMemberVariableType(Blueprint, Name);
	}
	if (ExistingType.IsSet() && UBlueprintEditorLibrary::PinTypeToJsonSchema(ExistingType.GetValue(), nullptr) == UBlueprintEditorLibrary::PinTypeToJsonSchema(RequestedType, nullptr))
	{
		return true;
	}
	const FString ExistingDesc = ExistingType.IsSet() ? PinTypeLabel(ExistingType.GetValue()) : FString(TEXT("unknown"));
	TArray<FString> Sorted = Names;
	Sorted.Sort();
	SortStringsClosestTo(Sorted, Name);
	const FString HowToList = Graph ? TEXT("call ListVariables") : TEXT("call ListVariables and ListEventDispatchers");
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
		"Variable \"%s\" already exists as %s, and %s was requested. Reuse it as-is, or add a variable with a unique name. Names already in use: %s"),
		*Name, *ExistingDesc, *PinTypeLabel(RequestedType), *SummarizeOptions(Sorted, HowToList)));
	bOutRaised = true;
	return false;
}

bool UBlueprintToolset::AssertVariableNameFree(UBlueprint* Blueprint, const FString& Name, UEdGraph* Graph)
{
	// The editor's add functions quietly pick a unique name when this one is taken, and the variable the caller
	// asked for would then not exist.
	UStruct* Scope = Graph && Blueprint->SkeletonGeneratedClass
		? static_cast<UStruct*>(FindUField<UFunction>(Blueprint->SkeletonGeneratedClass, Graph->GetFName()))
		: static_cast<UStruct*>(Blueprint->SkeletonGeneratedClass);
	if (!CheckNameFits(Name, TEXT("VariableName")))
	{
		return false;
	}
	const FName VarName(*Name);
	if (FBlueprintEditorUtils::FindUniqueKismetName(Blueprint, Name, Scope) == VarName)
	{
		return true;
	}
	FString User;
	const FProperty* Inherited = Blueprint->ParentClass ? FindFProperty<FProperty>(Blueprint->ParentClass, VarName) : nullptr;
	const UFunction* InheritedFunction = Blueprint->ParentClass ? Blueprint->ParentClass->FindFunctionByName(VarName) : nullptr;
	const UFunction* ScopeFunction = Cast<UFunction>(Scope);
	const FProperty* ScopeProperty = ScopeFunction ? FindFProperty<FProperty>(ScopeFunction, VarName) : nullptr;
	if (Inherited)
	{
		User = FString::Printf(TEXT("a variable inherited from %s"), *Inherited->GetOwnerClass()->GetName());
	}
	else if (InheritedFunction)
	{
		User = FString::Printf(TEXT("a function inherited from %s"), *InheritedFunction->GetOwnerClass()->GetName());
	}
	else if (Graph && ScopeProperty && ScopeProperty->HasAnyPropertyFlags(CPF_Parm))
	{
		User = FString::Printf(TEXT("a parameter of \"%s\""), *Graph->GetName());
	}
	else
	{
		User = FString::Printf(TEXT("a graph, function, event dispatcher, component or other member of %s"), *Blueprint->GetName());
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s name \"%s\" is already used by %s. Choose another name."),
		Graph ? TEXT("Local variable") : TEXT("Variable"), *Name, *User));
	return false;
}

void UBlueprintToolset::AddVariableWithType(UBlueprint* Blueprint, const FString& Name, FEdGraphPinType VarType, const FBlueprintAddVariableOptions& Options)
{
	const TOptional<FEdGraphPinType> Contained = ApplyContainer(VarType, Options.ContainerType);
	if (!Contained.IsSet())
	{
		return;
	}
	VarType = Contained.GetValue();
	UEdGraph* Graph = Options.Graph.IsSet() ? Options.Graph.GetValue().Get() : nullptr;
	if (!Graph)
	{
		const TCHAR* Kind = Blueprint->BlueprintType == BPTYPE_FunctionLibrary ? TEXT("Blueprint Function Library")
			: Blueprint->BlueprintType == BPTYPE_Interface ? TEXT("Blueprint Interface")
			: Blueprint->BlueprintType == BPTYPE_MacroLibrary ? TEXT("Blueprint Macro Library")
			: nullptr;
		if (Kind)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("\"%s\" is a %s, which cannot hold member variables.%s"),
				*Blueprint->GetName(), Kind, Blueprint->BlueprintType == BPTYPE_FunctionLibrary
					? TEXT(" Set Options.Graph to add a local variable to one of its functions.") : TEXT("")));
			return;
		}
	}
	const bool bReadOnly = Options.bReadOnly.Get(false);
	if (bReadOnly && Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("bReadOnly is only supported for member variables, not local variables. Omit Graph, or omit bReadOnly."));
		return;
	}
	bool bRaised = false;
	if (VariableCollision(Blueprint, Name, VarType, Graph, bRaised))
	{
		return;
	}
	if (bRaised) { return; }
	if (!AssertVariableNameFree(Blueprint, Name, Graph))
	{
		return;
	}
	const FString DefaultValue = Options.DefaultValue.Get(FString());
	FString DefaultValueProblem;
	if (!DefaultValue.IsEmpty() && !GetDefault<UEdGraphSchema_K2>()->DefaultValueSimpleValidation(
		VarType, FName(*Name), DefaultValue, nullptr, FText::GetEmpty(), &DefaultValueProblem))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Default value \"%s\" does not suit variable \"%s\" of type %s: %s"),
			*DefaultValue, *Name, *PinTypeLabel(VarType), *DefaultValueProblem));
		return;
	}
	if (Graph)
	{
		UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph);
		if (!Editor) { return; }
		if (!Editor->AddLocalVariable(FName(*Name), VarType, DefaultValue))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to add local variable \"%s\" to graph \"%s\""), *Name, *Graph->GetName()));
			return;
		}
	}
	else if (!UBlueprintEditorLibrary::AddMemberVariable(Blueprint, FName(*Name), VarType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to add variable \"%s\" to %s"), *Name, *Blueprint->GetName()));
		return;
	}
	else if (!DefaultValue.IsEmpty())
	{
		Blueprint->NewVariables[FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, FName(*Name))].DefaultValue = DefaultValue;
	}
	if (Options.Tooltip.IsSet() && !Options.Tooltip.GetValue().IsEmpty())
	{
		SetVariableTooltip(Blueprint, Name, Options.Tooltip.GetValue(), Graph);
	}
	if (Options.Category.IsSet() && !Options.Category.GetValue().IsEmpty())
	{
		SetVariableCategory(Blueprint, Name, Options.Category.GetValue(), Graph);
	}
	if (bReadOnly)
	{
		SetVariableReadOnly(Blueprint, Name, true);
	}
}

void UBlueprintToolset::AddVariable(UBlueprint* Blueprint, const FString& VariableName, const FString& TypeName, const FBlueprintAddVariableOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddVariable", "Add Variable"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	TOptional<FEdGraphPinType> VarType = MakeVariableType(TypeName, Options.ContainerType, false);
	if (!VarType.IsSet()) { return; }
	AddVariableWithType(Blueprint, VariableName, VarType.GetValue(), Options);
}

void UBlueprintToolset::AddStructVariable(UBlueprint* Blueprint, const FString& VariableName, UScriptStruct* StructType, const FBlueprintAddVariableOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddStructVariable", "Add Struct Variable"));
	if (!Blueprint || !StructType)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint and StructType must not be null."));
		return;
	}
	if (!CheckBlueprintType(StructType))
	{
		return;
	}
	AddVariableWithType(Blueprint, VariableName, UBlueprintEditorLibrary::GetStructType(StructType), Options);
}

void UBlueprintToolset::AddObjectVariable(UBlueprint* Blueprint, const FString& VariableName, UClass* ObjectClass, const FBlueprintAddVariableOptions& Options)
{
	const FScopedTransaction Transaction(LOCTEXT("AddObjectVariable", "Add Object Variable"));
	if (!Blueprint || !ObjectClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint and ObjectClass must not be null."));
		return;
	}
	if (!CheckBlueprintType(ObjectClass))
	{
		return;
	}
	AddVariableWithType(Blueprint, VariableName, UBlueprintEditorLibrary::GetObjectReferenceType(ObjectClass), Options);
}

void UBlueprintToolset::ChangeVariableType(UBlueprint* Blueprint, const FString& VariableName, const FString& TypeText, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("ChangeVariableType", "Change Variable Type"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (Graph && !FunctionGraphEditor(Graph))
	{
		return;
	}
	// A local is found in the graph but retyped through the Blueprint's function of the same name.
	const UBlueprint* GraphBlueprint = Graph ? FBlueprintEditorUtils::FindBlueprintForGraph(Graph) : Blueprint;
	if (Graph && GraphBlueprint != Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Graph \"%s\" belongs to %s, not %s. Pass a function graph of %s, from ListGraphs, to change one of its local variables."),
			*Graph->GetName(), GraphBlueprint ? *GraphBlueprint->GetName() : TEXT("no Blueprint"), *Blueprint->GetName(), *Blueprint->GetName()));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName, Graph))
	{
		return;
	}
	const FName VarName(*VariableName);
	if (Graph)
	{
		ChangeLocalVariableType(Blueprint, VarName, TypeText, Graph);
		return;
	}
	const int32 VarIndex = FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName);
	if (VarIndex == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" in \"%s\" is a component, not a member variable, so ChangeVariableType cannot retype it. Pass a member variable from ListVariables that is not a component."),
			*VariableName, *Blueprint->GetName()));
		return;
	}
	// A dispatcher's type is its signature graph; retyping it as a variable leaves that graph and its nodes behind.
	if (Blueprint->NewVariables[VarIndex].VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" in \"%s\" is an event dispatcher, not a variable, so ChangeVariableType cannot retype it. Call SetDispatcherSignature to change its params."),
			*VariableName, *Blueprint->GetName()));
		return;
	}
	const TOptional<FEdGraphPinType> NewType = MakeVariableType(TypeText, {}, false);
	if (!NewType.IsSet())
	{
		return;
	}
	if (Blueprint->NewVariables[VarIndex].VarType == NewType.GetValue())
	{
		return;
	}

	// Loaded Blueprints that inherit the variable hold getters and setters of it too.
	TArray<UBlueprint*> ChildBlueprints;
	for (TObjectIterator<UBlueprint> BlueprintIt; BlueprintIt; ++BlueprintIt)
	{
		if (*BlueprintIt == Blueprint || !BlueprintIt->ParentClass)
		{
			continue;
		}
		TArray<UBlueprint*> Ancestors;
		UBlueprint::GetBlueprintHierarchyFromClass(BlueprintIt->ParentClass, Ancestors);
		if (Ancestors.Contains(Blueprint))
		{
			ChildBlueprints.Add(*BlueprintIt);
		}
	}
	TArray<UBlueprint*> Holders = ChildBlueprints;
	Holders.Add(Blueprint);
	TArray<UK2Node*> VariableNodes;
	for (const UBlueprint* Holder : Holders)
	{
		TArray<UK2Node*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node>(Holder, Nodes);
		VariableNodes.Append(Nodes.FilterByPredicate([&VarName](const UK2Node* Node) { return Node->ReferencesVariable(VarName, nullptr); }));
	}

	UBlueprintEditorLibrary::ChangeMemberVariableType(Blueprint, VarName, NewType.GetValue());
	// The library regenerates the skeleton class before it stores the new type, so regenerate it again
	// for the nodes below to read the new type from it.
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	for (UBlueprint* ChildBlueprint : ChildBlueprints)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(ChildBlueprint);
	}
	const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
	for (UK2Node* VariableNode : VariableNodes)
	{
		Schema->ReconstructNode(*VariableNode, /*bIsBatchRequest=*/true);
	}
}

void UBlueprintToolset::ChangeLocalVariableType(UBlueprint* Blueprint, FName VarName, const FString& TypeText, UEdGraph* Graph)
{
	const TOptional<FEdGraphPinType> MaybeNewType = MakeVariableType(TypeText, {}, false);
	if (!MaybeNewType.IsSet())
	{
		return;
	}
	const FEdGraphPinType& NewType = MaybeNewType.GetValue();
	UFunction* Scope = LocalVariableScope(Blueprint, Graph);
	if (!Scope)
	{
		return;
	}
	UK2Node_FunctionEntry* Entry = nullptr;
	FBPVariableDescription* Local = FBlueprintEditorUtils::FindLocalVariable(Blueprint, Scope, VarName, &Entry);
	if (!Local || !Entry || Local->VarType == NewType)
	{
		return;
	}
	RetypeLocalVariable(*Blueprint, *Entry, *Local, Scope, NewType);
}

void UBlueprintToolset::RetypeLocalVariable(UBlueprint& Blueprint, UK2Node_FunctionEntry& Entry, FBPVariableDescription& Local,
	const UStruct* Scope, const FEdGraphPinType& NewType)
{
	const TArray<UK2Node*> Nodes = NodesForVariable(Blueprint, Local.VarName, Scope);
	Blueprint.Modify();
	Entry.Modify();
	Local.VarType = NewType;
	Local.DefaultValue.Empty();
	const UClass* ObjectClass = Cast<UClass>(NewType.PinSubCategoryObject.Get());
	if (ObjectClass && ObjectClass->IsChildOf(AActor::StaticClass()))
	{
		Local.PropertyFlags |= CPF_DisableEditOnTemplate;
	}
	else
	{
		Local.PropertyFlags &= ~CPF_DisableEditOnTemplate;
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
	for (UK2Node* Node : Nodes)
	{
		GetDefault<UEdGraphSchema_K2>()->ReconstructNode(*Node, /*bIsBatchRequest*/ true);
	}
}

TArray<FBlueprintVariableInfo> UBlueprintToolset::ListVariables(UBlueprint* Blueprint, TOptional<EBlueprintVariableScope> Scope, UEdGraph* Graph, bool bIncludeInherited)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	const EBlueprintVariableScope ResolvedScope = Scope.Get(EBlueprintVariableScope::Member);
	if (bIncludeInherited && ResolvedScope != EBlueprintVariableScope::Member)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"list_variables with scope %s does not take include_inherited; MEMBER is the only scope that leaves inherited variables out, so the only one that can be asked for them."),
			*ScopeName(ResolvedScope)));
		return {};
	}
	TOptional<TArray<FString>> NamesOpt = VariableNames(Blueprint, ResolvedScope, Graph, bIncludeInherited);
	if (!NamesOpt.IsSet())
	{
		return {};
	}
	const TArray<FString>& Names = NamesOpt.GetValue();
	TArray<FBlueprintVariableInfo> Result;
	if (ResolvedScope == EBlueprintVariableScope::Local)
	{
		for (const FString& Name : Names)
		{
			FBlueprintVariableInfo Info;
			Info.Name = Name;
			Info.bWritable = true;
			Result.Add(Info);
		}
		return Result;
	}
	for (const FString& Name : Names)
	{
		if (!UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(*Name), false)) { continue; }
		FBlueprintVariableInfo Info;
		Info.Name = Name;
		Info.bWritable = UBlueprintEditorLibrary::CanUserAccessMemberVariable(Blueprint, FName(*Name), true);
		Result.Add(Info);
	}
	return Result;
}

void UBlueprintToolset::SetVariableInstanceEditable(UBlueprint* Blueprint, const FString& VariableName, bool bInstanceEditable)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableInstanceEditable", "Set Variable Instance Editable"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName)) { return; }
	UBlueprintEditorLibrary::SetBlueprintVariableInstanceEditable(Blueprint, FName(*VariableName), bInstanceEditable);
}

bool UBlueprintToolset::GetVariableReadOnly(UBlueprint* Blueprint, const FString& VariableName)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return false;
	}
	if (!AssertVariableExists(Blueprint, VariableName))
	{
		return false;
	}
	return UBlueprintEditorLibrary::GetBlueprintVariableReadOnly(Blueprint, FName(*VariableName));
}

void UBlueprintToolset::SetVariableReadOnly(UBlueprint* Blueprint, const FString& VariableName, bool bReadOnly)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableReadOnly", "Set Variable Read Only"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName))
	{
		return;
	}
	UBlueprintEditorLibrary::SetBlueprintVariableReadOnly(Blueprint, FName(*VariableName), bReadOnly);
}

EBlueprintVariableReplication UBlueprintToolset::GetVariableReplication(UBlueprint* Blueprint, const FString& VariableName)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return EBlueprintVariableReplication::None;
	}
	if (!AssertVariableExists(Blueprint, VariableName)) { return EBlueprintVariableReplication::None; }
	return UBlueprintEditorLibrary::GetBlueprintVariableReplication(Blueprint, FName(*VariableName));
}

void UBlueprintToolset::SetVariableReplication(UBlueprint* Blueprint, const FString& VariableName, EBlueprintVariableReplication Replication)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableReplication", "Set Variable Replication"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName)) { return; }
	UBlueprintEditorLibrary::SetBlueprintVariableReplication(Blueprint, FName(*VariableName), Replication);
}

const FProperty* UBlueprintToolset::FlaggableMemberProperty(UBlueprint* Blueprint, const FString& VariableName)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	if (!AssertVariableExists(Blueprint, VariableName))
	{
		return nullptr;
	}
	const FName VarName(*VariableName);
	if (FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName) == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a member variable declared by %s, so its flags cannot be changed here. Change them on the Blueprint that declares it."),
			*VariableName, *Blueprint->GetName()));
		return nullptr;
	}
	const FProperty* Property = Blueprint->SkeletonGeneratedClass ? FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass, VarName) : nullptr;
	if (!Property)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Variable \"%s\" has not been compiled since it was added, so its flags cannot be checked yet. Call CompileBlueprint first."), *VariableName));
	}
	return Property;
}

FBlueprintVariableFlags UBlueprintToolset::GetVariableFlags(UBlueprint* Blueprint, const FString& VariableName)
{
	FBlueprintVariableFlags Flags;
	if (!FlaggableMemberProperty(Blueprint, VariableName))
	{
		return Flags;
	}
	const FName VarName(*VariableName);
	const FBPVariableDescription& Variable = Blueprint->NewVariables[FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName)];
	const auto MetaData = [&Variable](const FName Key)
	{
		const int32 Index = Variable.FindMetaDataEntryIndexForKey(Key);
		return Index == INDEX_NONE ? FString() : Variable.MetaDataArray[Index].DataValue;
	};
	Flags.bExposeOnSpawn = MetaData(FBlueprintMetadata::MD_ExposeOnSpawn) == TEXT("true");
	Flags.bPrivate = MetaData(FBlueprintMetadata::MD_Private) == TEXT("true");
	Flags.bExposeToCinematics = (Variable.PropertyFlags & CPF_Interp) != 0;
	Flags.bConfig = (Variable.PropertyFlags & CPF_Config) != 0;
	Flags.bTransient = (Variable.PropertyFlags & CPF_Transient) != 0;
	Flags.bSaveGame = (Variable.PropertyFlags & CPF_SaveGame) != 0;
	Flags.bAdvancedDisplay = (Variable.PropertyFlags & CPF_AdvancedDisplay) != 0;
	Flags.bDeprecated = (Variable.PropertyFlags & CPF_Deprecated) != 0;
	Flags.DeprecationMessage = MetaData(FBlueprintMetadata::MD_DeprecationMessage);
	Flags.SliderMin = MetaData(VariableFlagKeys::SliderMin);
	Flags.SliderMax = MetaData(VariableFlagKeys::SliderMax);
	Flags.ValueMin = MetaData(VariableFlagKeys::ValueMin);
	Flags.ValueMax = MetaData(VariableFlagKeys::ValueMax);
	Flags.Units = MetaData(VariableFlagKeys::Units);
	Flags.bBitmask = Variable.HasMetaData(FBlueprintMetadata::MD_Bitmask);
	Flags.BitmaskEnum = MetaData(FBlueprintMetadata::MD_BitmaskEnum);
	Flags.GetOptions = MetaData(FBlueprintMetadata::MD_GetOptions);
	Flags.bMultiLine = MetaData(VariableFlagKeys::MultiLine) == TEXT("true");
	Flags.ReplicationCondition = static_cast<EBlueprintReplicationCondition>(Variable.ReplicationCondition.GetValue());
	Flags.RepNotifyFunction = Variable.RepNotifyFunc.IsNone() ? FString() : Variable.RepNotifyFunc.ToString();
	return Flags;
}

bool UBlueprintToolset::AssertVariableFlagsApply(UBlueprint* Blueprint, const FProperty& Property, const FBlueprintVariableFlags& Flags)
{
	const FString Name = Property.GetName();
	const FBPVariableDescription& Variable = Blueprint->NewVariables[FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, Property.GetFName())];
	const FString TypeText = PinTypeDescription(Variable.VarType);
	const auto Refuse = [&Name, &TypeText](const TCHAR* Field, const TCHAR* Accepts)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s does not apply to variable \"%s\", which is %s. It applies to %s only."),
			Field, *Name, *TypeText, Accepts));
		return false;
	};
	const bool bIsInteger = Property.IsA<FIntProperty>();
	const bool bIsReal = Property.IsA<FFloatProperty>() || Property.IsA<FDoubleProperty>();
	const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property);
	const bool bIsNumber = bIsInteger || bIsReal || (ByteProperty && !ByteProperty->Enum);

	const TPair<const TCHAR*, const TOptional<FString>*> Ranges[] = {
		{ TEXT("SliderMin"), &Flags.SliderMin }, { TEXT("SliderMax"), &Flags.SliderMax }, { TEXT("ValueMin"), &Flags.ValueMin }, { TEXT("ValueMax"), &Flags.ValueMax } };
	for (const TPair<const TCHAR*, const TOptional<FString>*>& Range : Ranges)
	{
		const FString Value = Range.Value->Get(FString());
		if (Value.IsEmpty())
		{
			continue;
		}
		if (!bIsNumber)
		{
			return Refuse(Range.Key, TEXT("integer, byte and float variables"));
		}
		if (!Value.IsNumeric())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"%s \"%s\" is not a number. Pass a number such as \"0\" or \"2.5\", or an empty string to clear it."), Range.Key, *Value));
			return false;
		}
	}
	const FString Units = Flags.Units.Get(FString());
	if (!Units.IsEmpty())
	{
		if (!(bIsInteger || bIsReal || Property.IsA<FInt64Property>()))
		{
			return Refuse(TEXT("Units"), TEXT("integer and float variables"));
		}
		if (!UnitName(Units).IsSet())
		{
			TArray<FString> Supported;
			for (const TCHAR* Unit : FUnitConversion::GetSupportedUnits())
			{
				Supported.Add(Unit);
			}
			SortStringsClosestTo(Supported, Units);
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("\"%s\" is not a unit the editor supports. Supported units: %s"),
				*Units, *SummarizeOptions(Supported, TEXT("pass an empty string to clear the unit"))));
			return false;
		}
	}
	const FString BitmaskEnum = Flags.BitmaskEnum.Get(FString());
	if ((Flags.bBitmask.Get(false) || !BitmaskEnum.IsEmpty()) && !bIsInteger)
	{
		return Refuse(Flags.bBitmask.Get(false) ? TEXT("bBitmask") : TEXT("BitmaskEnum"), TEXT("integer variables"));
	}
	if (!BitmaskEnum.IsEmpty())
	{
		if (!Flags.bBitmask.Get(Variable.HasMetaData(FBlueprintMetadata::MD_Bitmask)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"BitmaskEnum needs variable \"%s\" to be a bitmask. Set bBitmask to true in the same call."), *Name));
			return false;
		}
		if (!CheckNameFits(BitmaskEnum, TEXT("BitmaskEnum")))
		{
			return false;
		}
		if (!Cast<UEnum>(ResolveEnumOrStruct(BitmaskEnum)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"BitmaskEnum \"%s\" does not name an enum. Pass an enum's bare name or object path, such as \"/Script/Engine.ECollisionChannel\"."),
				*BitmaskEnum));
			return false;
		}
	}
	const FString GetOptions = Flags.GetOptions.Get(FString());
	if (!GetOptions.IsEmpty())
	{
		if (!Property.IsA<FStrProperty>() && !Property.IsA<FNameProperty>())
		{
			return Refuse(TEXT("GetOptions"), TEXT("string and name variables"));
		}
		if (!Blueprint->SkeletonGeneratedClass->FindFunctionByName(UE::GraphDsl::Names::FindExistingName(GetOptions)))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"GetOptions function \"%s\" not found on %s. Add a function that returns an array of strings, compile, then set GetOptions to its name."),
				*GetOptions, *Blueprint->GetName()));
			return false;
		}
	}
	if (Flags.bMultiLine.Get(false))
	{
		const FProperty* Element = &Property;
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Element)) { Element = Array->Inner; }
		else if (const FSetProperty* Set = CastField<FSetProperty>(Element)) { Element = Set->ElementProp; }
		else if (const FMapProperty* Map = CastField<FMapProperty>(Element)) { Element = Map->ValueProp; }
		if (!Element->IsA<FStrProperty>() && !Element->IsA<FTextProperty>())
		{
			return Refuse(TEXT("bMultiLine"), TEXT("string and text variables"));
		}
	}
	const bool bReplicated = (Variable.PropertyFlags & CPF_Net) != 0;
	const bool bConditionSet = Flags.ReplicationCondition.Get(EBlueprintReplicationCondition::None) != EBlueprintReplicationCondition::None;
	if ((bConditionSet || !Flags.RepNotifyFunction.Get(FString()).IsEmpty()) && !bReplicated)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s needs variable \"%s\" to be replicated. Call SetVariableReplication with REPLICATED first."),
			bConditionSet ? TEXT("ReplicationCondition") : TEXT("RepNotifyFunction"), *Name));
		return false;
	}
	const FString RepNotifyFunction = Flags.RepNotifyFunction.Get(FString());
	if (!RepNotifyFunction.IsEmpty())
	{
		const UFunction* Function = Blueprint->SkeletonGeneratedClass->FindFunctionByName(UE::GraphDsl::Names::FindExistingName(RepNotifyFunction));
		if (!Function)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"RepNotifyFunction \"%s\" not found on %s. Add a function with no params with AddFunctionGraph, compile, then pass its name."),
				*RepNotifyFunction, *Blueprint->GetName()));
			return false;
		}
		if (Function->NumParms > 0)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"RepNotifyFunction \"%s\" takes params, so it cannot be called when \"%s\" replicates. Pass a function with no params."),
				*RepNotifyFunction, *Name));
			return false;
		}
	}
	// Matches the editor, which follows the header tool in refusing Config on object properties.
	const bool bConfigurable = Property.IsA<FClassProperty>() || Property.IsA<FSoftClassProperty>() || Property.IsA<FSoftObjectProperty>()
		|| (!Property.IsA<FObjectPropertyBase>() && !Property.IsA<FInterfaceProperty>());
	if (Flags.bConfig.Get(false) && !bConfigurable)
	{
		return Refuse(TEXT("bConfig"), TEXT("variables that are not object or interface references"));
	}
	return true;
}

void UBlueprintToolset::SetVariableFlags(UBlueprint* Blueprint, const FString& VariableName, const FBlueprintVariableFlags& Flags)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableFlags", "Set Variable Flags"));
	const FProperty* Property = FlaggableMemberProperty(Blueprint, VariableName);
	if (!Property || !AssertVariableFlagsApply(Blueprint, *Property, Flags))
	{
		return;
	}
	const FName VarName(*VariableName);
	Blueprint->Modify();
	const auto SetMetaData = [Blueprint, VarName](const FName Key, const FString& Value)
	{
		if (Value.IsEmpty())
		{
			FBlueprintEditorUtils::RemoveBlueprintVariableMetaData(Blueprint, VarName, nullptr, Key);
		}
		else
		{
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Blueprint, VarName, nullptr, Key, Value);
		}
	};
	const auto SetMetaDataText = [&SetMetaData](const FName Key, const TOptional<FString>& Value)
	{
		if (Value.IsSet())
		{
			SetMetaData(Key, Value.GetValue());
		}
	};
	const auto SetMetaDataFlag = [&SetMetaData](const FName Key, const TOptional<bool>& Value)
	{
		if (Value.IsSet())
		{
			SetMetaData(Key, Value.GetValue() ? TEXT("true") : FString());
		}
	};
	SetMetaDataFlag(FBlueprintMetadata::MD_ExposeOnSpawn, Flags.bExposeOnSpawn);
	SetMetaDataFlag(FBlueprintMetadata::MD_Private, Flags.bPrivate);
	SetMetaDataFlag(VariableFlagKeys::MultiLine, Flags.bMultiLine);
	if (Flags.bExposeToCinematics.IsSet()) { FBlueprintEditorUtils::SetInterpFlag(Blueprint, VarName, Flags.bExposeToCinematics.GetValue()); }
	if (Flags.bTransient.IsSet()) { FBlueprintEditorUtils::SetVariableTransientFlag(Blueprint, VarName, Flags.bTransient.GetValue()); }
	if (Flags.bSaveGame.IsSet()) { FBlueprintEditorUtils::SetVariableSaveGameFlag(Blueprint, VarName, Flags.bSaveGame.GetValue()); }
	if (Flags.bAdvancedDisplay.IsSet()) { FBlueprintEditorUtils::SetVariableAdvancedDisplayFlag(Blueprint, VarName, Flags.bAdvancedDisplay.GetValue()); }
	if (Flags.bDeprecated.IsSet()) { FBlueprintEditorUtils::SetVariableDeprecatedFlag(Blueprint, VarName, Flags.bDeprecated.GetValue()); }
	FBPVariableDescription& Variable = Blueprint->NewVariables[FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName)];
	if (Flags.bConfig.IsSet())
	{
		if (Flags.bConfig.GetValue())
		{
			Variable.PropertyFlags |= CPF_Config;
		}
		else
		{
			Variable.PropertyFlags &= ~CPF_Config;
		}
	}
	SetMetaDataText(FBlueprintMetadata::MD_DeprecationMessage, Flags.DeprecationMessage);
	SetMetaDataText(VariableFlagKeys::SliderMin, Flags.SliderMin);
	SetMetaDataText(VariableFlagKeys::SliderMax, Flags.SliderMax);
	SetMetaDataText(VariableFlagKeys::ValueMin, Flags.ValueMin);
	SetMetaDataText(VariableFlagKeys::ValueMax, Flags.ValueMax);
	if (Flags.Units.IsSet())
	{
		SetMetaData(VariableFlagKeys::Units, Flags.Units.GetValue().IsEmpty() ? FString() : UnitName(Flags.Units.GetValue()).GetValue());
	}
	SetMetaDataText(FBlueprintMetadata::MD_GetOptions, Flags.GetOptions);
	const bool bBitmaskChanged = (Flags.bBitmask.IsSet() && Flags.bBitmask.GetValue() != Variable.HasMetaData(FBlueprintMetadata::MD_Bitmask))
		|| Flags.BitmaskEnum.IsSet();
	if (Flags.bBitmask.IsSet())
	{
		if (Flags.bBitmask.GetValue())
		{
			// The editor stores the bitmask flag as a key with an empty value.
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Blueprint, VarName, nullptr, FBlueprintMetadata::MD_Bitmask, FString());
		}
		else
		{
			FBlueprintEditorUtils::RemoveBlueprintVariableMetaData(Blueprint, VarName, nullptr, FBlueprintMetadata::MD_Bitmask);
			FBlueprintEditorUtils::RemoveBlueprintVariableMetaData(Blueprint, VarName, nullptr, FBlueprintMetadata::MD_BitmaskEnum);
		}
	}
	if (Flags.BitmaskEnum.IsSet())
	{
		const UEnum* Enum = Flags.BitmaskEnum.GetValue().IsEmpty() ? nullptr : Cast<UEnum>(ResolveEnumOrStruct(Flags.BitmaskEnum.GetValue()));
		SetMetaData(FBlueprintMetadata::MD_BitmaskEnum, Enum ? FTopLevelAssetPath(Enum).ToString() : FString());
	}
	if (Flags.ReplicationCondition.IsSet())
	{
		Variable.ReplicationCondition = static_cast<ELifetimeCondition>(Flags.ReplicationCondition.GetValue());
	}
	if (Flags.RepNotifyFunction.IsSet())
	{
		const FName RepNotifyFunc(*Flags.RepNotifyFunction.GetValue());
		Variable.RepNotifyFunc = RepNotifyFunc;
		if (RepNotifyFunc.IsNone())
		{
			Variable.PropertyFlags &= ~CPF_RepNotify;
		}
		else
		{
			Variable.PropertyFlags |= CPF_RepNotify;
		}
	}
	if (bBitmaskChanged)
	{
		// Getter and setter pins show a bitmask differently, so they are rebuilt.
		for (UK2Node* Node : NodesForVariable(*Blueprint, VarName, nullptr))
		{
			GetDefault<UEdGraphSchema_K2>()->ReconstructNode(*Node, /*bIsBatchRequest*/ true);
		}
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

FString UBlueprintToolset::GetVariableCategory(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return FString();
	}
	if (!AssertVariableExists(Blueprint, VariableName, Graph)) { return FString(); }
	// Source string: a category the caller set reads back as set, not as its translation.
	return UBlueprintEditorLibrary::GetBlueprintVariableCategory(Blueprint, FName(*VariableName), Graph).BuildSourceString();
}

void UBlueprintToolset::SetVariableCategory(UBlueprint* Blueprint, const FString& VariableName, const FString& Category, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableCategory", "Set Variable Category"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName, Graph)) { return; }
	UBlueprintEditorLibrary::SetBlueprintVariableCategory(Blueprint, FName(*VariableName), FText::FromString(Category), Graph);
}

FString UBlueprintToolset::GetVariableTooltip(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return FString();
	}
	if (!AssertVariableExists(Blueprint, VariableName, Graph)) { return FString(); }
	return UBlueprintEditorLibrary::GetBlueprintVariableTooltip(Blueprint, FName(*VariableName), Graph);
}

void UBlueprintToolset::SetVariableTooltip(UBlueprint* Blueprint, const FString& VariableName, const FString& Tooltip, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("SetVariableTooltip", "Set Variable Tooltip"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName, Graph)) { return; }
	UBlueprintEditorLibrary::SetBlueprintVariableTooltip(Blueprint, FName(*VariableName), Tooltip, Graph);
}

void UBlueprintToolset::RemoveVariable(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("RemoveVariable", "Remove Variable"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (Graph)
	{
		UBlueprintGraphEditor* Editor = FunctionGraphEditor(Graph);
		if (!Editor) { return; }
		if (!Editor->RemoveLocalVariable(UE::GraphDsl::Names::FindExistingName(VariableName)))
		{
			TArray<FString> Names = VariableNames(Blueprint, EBlueprintVariableScope::Local, Graph).Get(TArray<FString>());
			Names.Sort();
			SortStringsClosestTo(Names, VariableName);
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"Local variable \"%s\" not found in graph \"%s\". Available local variables: %s"),
				*VariableName, *Graph->GetName(), *SummarizeOptions(Names, TEXT("call ListVariables"))));
			return;
		}
		return;
	}
	const FName MemberName = UE::GraphDsl::Names::FindExistingName(VariableName);
	if (FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, MemberName) == INDEX_NONE)
	{
		TArray<FString> Names = VariableNames(Blueprint, EBlueprintVariableScope::Member, nullptr).Get(TArray<FString>());
		Names.Sort();
		SortStringsClosestTo(Names, VariableName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Member variable \"%s\" not found in \"%s\". Available variables: %s"),
			*VariableName, *Blueprint->GetName(), *SummarizeOptions(Names, TEXT("call ListVariables and ListEventDispatchers"))));
		return;
	}
	Blueprint->Modify();
	FBlueprintEditorUtils::RemoveMemberVariable(Blueprint, MemberName);
}

void UBlueprintToolset::MoveVariable(UBlueprint* Blueprint, const FString& VariableName, int32 NewIndex)
{
	const FScopedTransaction Transaction(LOCTEXT("MoveVariable", "Move Variable"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if (!AssertVariableExists(Blueprint, VariableName))
	{
		return;
	}
	const FName VarName(*VariableName);
	const int32 From = FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName);
	if (From == INDEX_NONE)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a member variable declared by %s, so it cannot be moved here. Move it in the Blueprint that declares it."),
			*VariableName, *Blueprint->GetName()));
		return;
	}
	// Dispatchers are stored among the variables but listed apart from them, so positions count variables only.
	const auto IsListedVariable = [](const FBPVariableDescription& Variable) { return Variable.VarType.PinCategory != UEdGraphSchema_K2::PC_MCDelegate; };
	TArray<int32> Others;
	for (int32 Index = 0; Index < Blueprint->NewVariables.Num(); ++Index)
	{
		if (Index != From && IsListedVariable(Blueprint->NewVariables[Index]))
		{
			Others.Add(Index);
		}
	}
	if (NewIndex < 0 || NewIndex > Others.Num())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"NewIndex %d is out of range: %s has %d member variables, so pass 0 to %d."),
			NewIndex, *Blueprint->GetName(), Others.Num() + 1, Others.Num()));
		return;
	}
	Blueprint->Modify();
	int32 To = NewIndex < Others.Num() ? Others[NewIndex] : (Others.IsEmpty() ? From : Others.Last() + 1);
	FBPVariableDescription Moved = Blueprint->NewVariables[From];
	Blueprint->NewVariables.RemoveAt(From);
	if (To > From)
	{
		--To;
	}
	Blueprint->NewVariables.Insert(MoveTemp(Moved), To);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

void UBlueprintToolset::MoveVariableToParent(UBlueprint* Blueprint, const FString& VariableName)
{
	const FScopedTransaction Transaction(LOCTEXT("MoveVariableToParent", "Move Variable To Parent"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	// A lookup: a name too long for an FName finds nothing instead of being built.
	const FName VarName = UE::GraphDsl::Names::FindExistingName(VariableName);
	const int32 VarIndex = FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, VarName);
	if (VarIndex == INDEX_NONE)
	{
		// An inherited variable is named with the Blueprint that declares it; an unknown name gets the usual list.
		UBlueprint* Declaring = nullptr;
		if (FBlueprintEditorUtils::FindNewVariableIndexAndBlueprint(Blueprint, VarName, Declaring) == INDEX_NONE || !Declaring)
		{
			AssertVariableExists(Blueprint, VariableName);
			return;
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a member variable declared by %s: %s declares it. Call MoveVariableToParent on %s to move it further up."),
			*VariableName, *Blueprint->GetName(), *Declaring->GetName(), *Declaring->GetName()));
		return;
	}
	UBlueprint* ParentBlueprint = UBlueprint::GetBlueprintFromClass(Blueprint->ParentClass);
	if (!ParentBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"%s's parent class %s is not a Blueprint, so it cannot take the variable \"%s\". Reparent %s to a Blueprint with SetParent first, or keep the variable where it is."),
			*Blueprint->GetName(), Blueprint->ParentClass ? *Blueprint->ParentClass->GetName() : TEXT("(missing)"), *VariableName, *Blueprint->GetName()));
		return;
	}
	const FBPVariableDescription& Variable = Blueprint->NewVariables[VarIndex];
	// What moves is the variable alone; a graph or function it needs stays in the child, so a move that would break on that is refused.
	if (Variable.VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is an event dispatcher: its signature graph stays in %s, so %s would get a dispatcher without a signature. Add the dispatcher to %s with AddEventDispatcher instead."),
			*VariableName, *Blueprint->GetName(), *ParentBlueprint->GetName(), *ParentBlueprint->GetName()));
		return;
	}
	if (Variable.HasMetaData(FBlueprintMetadata::MD_Private) && Variable.GetMetaData(FBlueprintMetadata::MD_Private) == TEXT("true") && !NodesForVariable(*Blueprint, Variable.VarName, nullptr).IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is private, and %s still uses it: declared private by %s, it would be hidden from those uses. Clear its private flag with SetVariableFlags, or remove the uses, first."),
			*VariableName, *Blueprint->GetName(), *ParentBlueprint->GetName()));
		return;
	}
	if (Variable.RepNotifyFunc != NAME_None)
	{
		const UClass* ParentClass = ParentBlueprint->SkeletonGeneratedClass ? ParentBlueprint->SkeletonGeneratedClass.Get() : ParentBlueprint->GeneratedClass.Get();
		if (!ParentClass || !ParentClass->FindFunctionByName(Variable.RepNotifyFunc))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
				"\"%s\" replicates with the RepNotify function %s, which only %s has, so %s could not call it. Add %s to %s first, or set the replication to Replicated."),
				*VariableName, *Variable.RepNotifyFunc.ToString(), *Blueprint->GetName(), *ParentBlueprint->GetName(),
				*Variable.RepNotifyFunc.ToString(), *ParentBlueprint->GetName()));
			return;
		}
	}
	// As the My Blueprint panel's Move to Parent Class does it, except that the parent is recorded first so an undo
	// recompiles it before the child, which would otherwise declare the variable again while the parent still has it.
	ParentBlueprint->Modify();
	Blueprint->Modify();
	FBPVariableDescription Moved = Blueprint->NewVariables[VarIndex];
	Blueprint->NewVariables.RemoveAt(VarIndex);
	// The compiled default is the one the details panel shows, so it travels with the variable.
	const UClass* GeneratedClass = Blueprint->GeneratedClass;
	const FProperty* Property = GeneratedClass ? FindFProperty<FProperty>(GeneratedClass, Moved.VarName) : nullptr;
	if (const void* Value = Property ? Property->ContainerPtrToValuePtr<void>(GeneratedClass->GetDefaultObject()) : nullptr)
	{
		Moved.DefaultValue.Empty();
		Property->ExportTextItem_Direct(Moved.DefaultValue, Value, Value, nullptr, PPF_SerializedAsImportText);
	}
	ParentBlueprint->NewVariables.Add(Moved);
	// The parent declares the variable before the child recompiles against it.
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(ParentBlueprint);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FBlueprintEditorUtils::ValidateBlueprintChildVariables(ParentBlueprint, Moved.VarName);
}

TArray<FString> UBlueprintToolset::MemberCategoryRoots(UBlueprint* Blueprint)
{
	TArray<FString> Roots;
	auto AddRoot = [&Roots](const FText& Category)
	{
		FString Root = Category.ToString();
		int32 Delimiter = INDEX_NONE;
		if (Root.FindChar(TEXT('|'), Delimiter))
		{
			Root.LeftInline(Delimiter);
		}
		if (!Root.IsEmpty())
		{
			Roots.AddUnique(Root);
		}
	};
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		AddRoot(Variable.Category);
	}
	for (const TArray<TObjectPtr<UEdGraph>>* Graphs : { &Blueprint->FunctionGraphs, &Blueprint->MacroGraphs })
	{
		for (UEdGraph* Graph : *Graphs)
		{
			if (UBlueprintGraphEditor* Editor = Graph ? UBlueprintGraphEditor::GetGraphEditor(Graph) : nullptr)
			{
				AddRoot(Editor->GetFunctionCategory());
			}
		}
	}
	return Roots;
}

void UBlueprintToolset::MoveCategory(UBlueprint* Blueprint, const FString& Category, const FString& BeforeCategory)
{
	const FScopedTransaction Transaction(LOCTEXT("MoveCategory", "Move Category"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	const TArray<FString> Roots = MemberCategoryRoots(Blueprint);
	auto FindRoot = [&Roots](const FString& Text) -> const FString*
	{
		int32 Delimiter = INDEX_NONE;
		const FString Root = Text.FindChar(TEXT('|'), Delimiter) ? Text.Left(Delimiter) : Text;
		return Roots.FindByPredicate([&Root](const FString& Candidate) { return Candidate.Equals(Root, ESearchCase::IgnoreCase); });
	};
	const FString* Moved = FindRoot(Category);
	const FString* Target = FindRoot(BeforeCategory);
	if (!Moved || !Target)
	{
		TArray<FString> Names = Roots;
		SortStringsClosestTo(Names, Moved ? BeforeCategory : Category);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not a category of %s's variables, functions, macros or event dispatchers. Pass one of its categories: %s"),
			Moved ? *BeforeCategory : *Category, *Blueprint->GetName(), *SummarizeOptions(Names, TEXT("call ListVariables and GetFunctionFlags to see them"))));
		return;
	}
	// A category is free text and can be longer than a name, which is fatal to build for the sorting.
	if (!CheckNameFits(*Moved, TEXT("Category")) || !CheckNameFits(*Target, TEXT("BeforeCategory")))
	{
		return;
	}
	if (Moved == Target)
	{
		return;
	}
	// As the My Blueprint panel's category drag does; the panel also files a category it has not listed yet at the end.
	Blueprint->Modify();
	TArray<FName>& Sorting = Blueprint->CategorySorting;
	for (const FString* Root : { Target, Moved })
	{
		Sorting.AddUnique(FName(**Root));
	}
	Sorting.Remove(FName(**Moved));
	Sorting.Insert(FName(**Moved), Sorting.IndexOfByKey(FName(**Target)));
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
}

UFunction* UBlueprintToolset::LocalVariableScope(UBlueprint* Blueprint, UEdGraph* Graph)
{
	UFunction* Scope = Blueprint->SkeletonGeneratedClass ? FindUField<UFunction>(Blueprint->SkeletonGeneratedClass, Graph->GetFName()) : nullptr;
	if (!Scope)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" has not been compiled since it was added, so its local variables cannot be changed yet. Call CompileBlueprint first."),
			*Graph->GetName()));
	}
	return Scope;
}

void UBlueprintToolset::RenameVariable(UBlueprint* Blueprint, const FString& VariableName, const FString& NewName, UEdGraph* Graph)
{
	const FScopedTransaction Transaction(LOCTEXT("RenameVariable", "Rename Variable"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	if ((Graph && !FunctionGraphEditor(Graph)) || !AssertVariableExists(Blueprint, VariableName, Graph) || NewName == VariableName)
	{
		return;
	}
	UStruct* Scope = Blueprint->SkeletonGeneratedClass;
	if (Graph)
	{
		Scope = LocalVariableScope(Blueprint, Graph);
		if (!Scope)
		{
			return;
		}
	}
	if (!CheckNameFits(NewName, TEXT("NewName")))
	{
		return;
	}
	const FName OldFName(*VariableName);
	const FName NewFName(*NewName);
	const EValidatorResult Validity = FKismetNameValidator(Blueprint, OldFName, Scope).IsValid(NewName);
	if (Validity == EValidatorResult::AlreadyInUse || Validity == EValidatorResult::LocallyInUse)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is already used by a variable, function, graph, component or param of %s. Choose another name for \"%s\"."),
			*NewName, *Blueprint->GetName(), *VariableName));
		return;
	}
	if (Validity != EValidatorResult::Ok)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Cannot rename variable \"%s\" to \"%s\": %s"),
			*VariableName, *NewName, *INameValidatorInterface::GetErrorText(NewName, Validity).ToString()));
		return;
	}
	if (Graph)
	{
		FBlueprintEditorUtils::RenameLocalVariable(Blueprint, Scope, OldFName, NewFName);
	}
	else
	{
		// RenameMemberVariable asks in a modal dialog before renaming a variable that has a notify function, and then
		// drops the function. The function is detached around the rename and kept, so the variable still notifies.
		FBPVariableDescription& Member = Blueprint->NewVariables[FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, OldFName)];
		// RenameMemberVariable moves only this Blueprint's own nodes of a dispatcher; RenameDispatcher moves other loaded Blueprints' too.
		if (Member.VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate)
		{
			RenameDispatcher(Blueprint, VariableName, NewName);
			return;
		}
		const FName RepNotifyFunc = Member.RepNotifyFunc;
		Blueprint->Modify();
		Member.RepNotifyFunc = NAME_None;
		FBlueprintEditorUtils::RenameMemberVariable(Blueprint, OldFName, NewFName);
		FBlueprintEditorUtils::SetBlueprintVariableRepNotifyFunc(Blueprint, NewFName, RepNotifyFunc);
	}
}

// -------------------------------------------------------------------------
// Event dispatchers
// -------------------------------------------------------------------------

UEdGraph* UBlueprintToolset::AddEventDispatcher(UBlueprint* Blueprint, const FString& Name)
{
	const FScopedTransaction Transaction(LOCTEXT("AddEventDispatcher", "Add Event Dispatcher"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return nullptr;
	}
	if (!CheckNameFits(Name, TEXT("Name")))
	{
		return nullptr;
	}
	if (!UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, FName(*Name)))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to add event dispatcher \"%s\" to %s. It may already exist."), *Name, *Blueprint->GetName()));
		return nullptr;
	}
	UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditorByName(Blueprint, FName(*Name));
	if (!Editor)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Dispatcher \"%s\" was created but its signature graph could not be found."), *Name));
		return nullptr;
	}
	return Editor->GetGraph();
}

TArray<UEdGraph*> UBlueprintToolset::ListEventDispatchers(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return {};
	}
	TArray<UEdGraph*> Result;
	for (const FName& Name : UBlueprintEditorLibrary::ListEventDispatchers(Blueprint))
	{
		if (UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditorByName(Blueprint, Name))
		{
			Result.Add(Editor->GetGraph());
		}
	}
	return Result;
}

void UBlueprintToolset::RenameDispatcher(UBlueprint* Blueprint, const FString& Name, const FString& NewName)
{
	const FScopedTransaction Transaction(LOCTEXT("RenameDispatcher", "Rename Dispatcher"));
	if (!Blueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Blueprint must not be null."));
		return;
	}
	const FName OldFName = UE::GraphDsl::Names::FindExistingName(Name);
	const TArray<FName> Dispatchers = UBlueprintEditorLibrary::ListEventDispatchers(Blueprint);
	if (!Dispatchers.Contains(OldFName))
	{
		TArray<FString> Names;
		for (const FName& Dispatcher : Dispatchers)
		{
			Names.Add(Dispatcher.ToString());
		}
		Names.Sort();
		SortStringsClosestTo(Names, Name);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Event dispatcher \"%s\" not found in \"%s\". Available dispatchers: %s"),
			*Name, *Blueprint->GetName(), *SummarizeOptions(Names, TEXT("call ListEventDispatchers"))));
		return;
	}
	if (NewName == Name || !AssertMemberNameFree(Blueprint, TEXT("event dispatcher"), Name, NewName))
	{
		return;
	}
	const FName NewFName(*NewName);
	FBlueprintEditorUtils::RenameMemberVariable(Blueprint, OldFName, NewFName);

	// RenameMemberVariable moves only this Blueprint's own dispatcher nodes to the new name.
	const auto IsOwnedByBlueprint = [Blueprint](const UClass* Class)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			if (UBlueprint::GetBlueprintFromClass(Class) == Blueprint)
			{
				return true;
			}
		}
		return false;
	};
	for (TObjectIterator<UK2Node_BaseMCDelegate> It(RF_ClassDefaultObject | RF_Transient); It; ++It)
	{
		UK2Node_BaseMCDelegate* Node = *It;
		if (!Node->GetGraph() || Node->DelegateReference.GetMemberName() != OldFName)
		{
			continue;
		}
		if (Node->DelegateReference.IsSelfContext())
		{
			const UBlueprint* NodeBlueprint = FBlueprintEditorUtils::FindBlueprintForNode(Node);
			if (NodeBlueprint && NodeBlueprint != Blueprint && IsOwnedByBlueprint(NodeBlueprint->ParentClass))
			{
				Node->Modify();
				Node->DelegateReference.SetSelfMember(NewFName);
			}
		}
		else if (IsOwnedByBlueprint(Node->DelegateReference.GetMemberParentClass()))
		{
			Node->Modify();
			Node->DelegateReference.SetExternalMember(NewFName, Blueprint->GeneratedClass);
		}
	}
}

void UBlueprintToolset::SetDispatcherSignature(UEdGraph* DispatcherGraph, const FString& FunctionName)
{
	const FScopedTransaction Transaction(LOCTEXT("SetDispatcherSignature", "Set Dispatcher Signature"));
	if (!DispatcherGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DispatcherGraph must not be null."));
		return;
	}
	if (!IsDispatcherGraph(DispatcherGraph))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"\"%s\" is not an event dispatcher graph. Pass a graph that AddEventDispatcher or ListEventDispatchers returns."), *DispatcherGraph->GetName()));
		return;
	}
	UBlueprint* Blueprint = CastChecked<UBlueprint>(DispatcherGraph->GetOuter());
	UClass* Scope = Blueprint->SkeletonGeneratedClass;
	UFunction* Signature = Scope ? Scope->FindFunctionByName(UE::GraphDsl::Names::FindExistingName(FunctionName)) : nullptr;
	if (!Signature)
	{
		TArray<FString> Names;
		if (Scope)
		{
			for (TFieldIterator<UFunction> It(Scope, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				if (UEdGraphSchema_K2::FunctionCanBeUsedInDelegate(*It) && !UEdGraphSchema_K2::HasFunctionAnyOutputParameter(*It))
				{
					Names.Add(It->GetName());
				}
			}
		}
		Names.Sort();
		SortStringsClosestTo(Names, FunctionName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Function \"%s\" not found on %s; a function added since the last compile is found once CompileBlueprint runs. Functions whose signature can be copied: %s"),
			*FunctionName, *Blueprint->GetName(), *SummarizeOptions(Names, TEXT("call ListFunctions"))));
		return;
	}
	if (Signature->GetFName() == DispatcherGraph->GetFName())
	{
		return;
	}
	if (UEdGraphSchema_K2::HasFunctionAnyOutputParameter(Signature) || !UEdGraphSchema_K2::FunctionCanBeUsedInDelegate(Signature))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Function \"%s\" has outputs or cannot be bound as an event, so a dispatcher cannot take its signature. Pass a function with inputs only."),
			*FunctionName));
		return;
	}
	TArray<UK2Node_FunctionEntry*> Entries;
	DispatcherGraph->GetNodesOfClass(Entries);
	if (Entries.Num() != 1)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Event dispatcher \"%s\" has no signature entry node to copy the params into."),
			*DispatcherGraph->GetName()));
		return;
	}
	UK2Node_FunctionEntry* Entry = Entries[0];
	const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
	Entry->Modify();
	while (!Entry->UserDefinedPins.IsEmpty())
	{
		Entry->RemoveUserDefinedPin(Entry->UserDefinedPins[0]);
	}
	for (TFieldIterator<FProperty> It(Signature); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		FEdGraphPinType PinType;
		Schema->ConvertPropertyToPinType(*It, PinType);
		Entry->CreateUserDefinedPin(It->GetFName(), PinType, EGPD_Output);
	}
	const bool bSavedDisableOrphanSaving = Entry->bDisableOrphanPinSaving;
	Entry->bDisableOrphanPinSaving = true;
	Entry->ReconstructNode();
	Entry->bDisableOrphanPinSaving = bSavedDisableOrphanSaving;
	Schema->HandleParameterDefaultValueChanged(Entry);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
}

// -------------------------------------------------------------------------
// UToolsetDefinition
// -------------------------------------------------------------------------

bool UBlueprintToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

#undef LOCTEXT_NAMESPACE
