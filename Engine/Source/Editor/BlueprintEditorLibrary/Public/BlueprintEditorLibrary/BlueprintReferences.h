// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Math/Vector2D.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectMacros.h"

#include "BlueprintReferences.generated.h"

#define UE_API BLUEPRINTEDITORLIBRARY_API

class UActorComponent;
class UBlueprint;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
class UClass;
struct FEdGraphPinType;

/** A palette entry matched to the reference that creates it. Text fields are as the editor displays them. */
USTRUCT(BlueprintType)
struct FBlueprintNodeReferenceMatch
{
	GENERATED_BODY()

	/** The reference that creates the node, e.g. "KismetSystemLibrary.PrintString" or "cast Pawn". */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FString Reference;

	/** The menu name as the editor displays it. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FText PaletteName;

	/** The menu category path as the editor displays it. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FText Category;

	/** The class, struct or asset the member belongs to, spelled as in Reference. Empty for nodes that are not class members. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FString Owner;
};

/** How a function or event is implemented on a Blueprint, or how CreateEntryPoint would implement it. */
UENUM(BlueprintType)
enum class EBlueprintImplementationForm : uint8
{
	None,
	EventNode,
	FunctionGraph,
};

/** A function or event visible on a Blueprint, with the references that call it and implement it. */
USTRUCT(BlueprintType)
struct FBlueprintFunctionReference
{
	GENERATED_BODY()

	/** The reference that creates a call to it, e.g. "self.SetBlocksIsSelected". Empty when it cannot be called. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FString CallReference;

	/** The identity CreateEntryPoint takes, e.g. "entry self.ReceiveBeginPlay" or "entry Custom|Fire". Empty when it cannot be implemented here. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FString EntryReference;

	/** How it is implemented, or how CreateEntryPoint would implement it. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	EBlueprintImplementationForm ImplementedAs = EBlueprintImplementationForm::None;

	/** True if it already has a graph or node on the Blueprint; false if it is only available to implement or override. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	bool bIsImplemented = false;

	/** Short human-readable description, e.g. the tooltip shown in the editor. Empty if none. */
	UPROPERTY(BlueprintReadOnly, Category = "Blueprint Graph References")
	FText Description;
};

/**
 * C++ entry points for Blueprint node references. Fallible calls report through OutError and never raise
 * or log, so C++ callers can surface the message their own way. UBlueprintEditorLibrary wraps these for
 * script and Blueprint use.
 *
 * Entry nodes that are not built in name themselves: a node class that implements IK2Node_EventNodeInterface gives its reference
 * identity by overriding GetReferenceFamily, GetReferenceIdentity and InitializeFromReferenceIdentity. Those nodes read back as
 * "entry <identity>" and take part in CreateEntryPoint, the entry-point refusal of CreateNodeFromReference, and the duplicate and
 * event-graph rules; nothing is registered.
 */
namespace UE::BlueprintReferences
{
	UE_API FString PinTypeToText(const FEdGraphPinType& PinType);
	UE_API bool PinTypeFromText(const FString& Text, FEdGraphPinType& OutPinType, FString& OutError);
	UE_API FString GetNodeReference(const UEdGraphNode& Node);
	UE_API FString GetNodeAnchorName(const UEdGraphNode& Node);
	UE_API TArray<FBlueprintNodeReferenceMatch> FindNodeReferences(UEdGraph& Graph, const FString& Query);

	/**
	 * FindNodeReferences restricted to nodes that can connect to ContextPins. Macros are not restricted by pins. A null pin, or a pin
	 * from another graph, is logged and yields no matches. An empty ContextPins behaves as the two-argument form.
	 */
	UE_API TArray<FBlueprintNodeReferenceMatch> FindNodeReferences(UEdGraph& Graph, const FString& Query, TConstArrayView<UEdGraphPin*> ContextPins);

	/**
	 * Every node reference whose palette entry equals MenuText: a menu name, optionally preceded by its category path and '|'.
	 * Equality ignores case and spaces, and matches are in palette order.
	 */
	UE_API TArray<FBlueprintNodeReferenceMatch> FindReferencesForPaletteEntry(UEdGraph& Graph, const FString& MenuText);
	UE_API TArray<FBlueprintNodeReferenceMatch> GetPaletteEntriesForReference(UEdGraph& Graph, const FString& Reference);

	/**
	 * Every function and event visible on Blueprint, one entry each: locally defined functions and custom events, overridable inherited
	 * functions and events, and interface functions and events. It covers what UBlueprintEditorLibrary::ListFunctions and ListEvents cover
	 * together, with the references CreateNodeFromReference and CreateEntryPoint take. It reconciles the Blueprint's interface list first,
	 * as the editor's override menu does.
	 */
	UE_API TArray<FBlueprintFunctionReference> ListFunctionReferences(UBlueprint& Blueprint);

	/** Creates the node Reference names. Returns null with OutError set when the reference is malformed, unresolved, or names a declaration (a timeline or add-component node) or an entry point (see CreateEntryPoint). */
	UE_API UEdGraphNode* CreateNodeFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError);

	/**
	 * Creates the entry point Identity names, with or without the leading "entry " that GetNodeReference returns. An inherited or
	 * interface function becomes an event node (which needs an event graph) or an override function graph, whichever the engine requires;
	 * the result is the event node or the new graph's function entry node, and Location applies to the event node only.
	 * Returns null with OutError set for a function the Blueprint declares itself, an identity that names no function, or a duplicate.
	 */
	UE_API UEdGraphNode* CreateEntryPoint(UEdGraph& Graph, const FString& Identity, FVector2D Location, FString& OutError);

	/** Declares a timeline named Name and places its node. EventGraph must be an event graph of a Blueprint that supports timelines. */
	UE_API UEdGraphNode* AddTimeline(UEdGraph& EventGraph, const FString& Name, FVector2D Location, FString& OutError);

	/** Places an add-component node for ComponentClass, creating its template. Graph must belong to an actor Blueprint. */
	UE_API UEdGraphNode* AddComponentNode(UEdGraph& Graph, TSubclassOf<UActorComponent> ComponentClass, FVector2D Location, FString& OutError);
}

#undef UE_API
