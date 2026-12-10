// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "EdGraph/EdGraphPin.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"
#include "UObject/NameTypes.h"

class FProperty;
class UEdGraph;
class UEdGraphNode;
class UEdGraphNode_Comment;
class UScriptStruct;
class UStruct;

/**
 * Helpers for editing an EdGraph from script: nodes addressed by name, pins by "Node.Pin" path and struct properties by
 * "Member.Sub[Index]" path.
 *
 * Nothing here knows about anim trees. It depends only on UEdGraph and reflection, so it can move to a shared module if
 * another graph type wants a scripting API in the same style.
 */
namespace UE::UAF::UncookedOnly::EdGraphScripting
{
	// Nodes and pins

	/** The node named NodeName in Graph. Node names are the nodes' object names, so they are unique within a graph. */
	UEdGraphNode* FindNodeByName(const UEdGraph& Graph, FName NodeName);

	/** Splits "Node.Rest" at its first '.', which cannot appear in an object name. False when there is no '.'. */
	bool SplitNodePath(const FString& InPath, FString& OutNodeName, FString& OutRest);

	/** The pin a "Node.Pin" path names, or null with OutError saying why. */
	UEdGraphPin* ResolvePinPath(const UEdGraph& Graph, const FString& InPinPath, FString& OutError);

	/** "Node.Pin" for Pin. */
	FString MakePinPath(const UEdGraphPin& Pin);

	/** Whether InName can name a node: a valid object name with no '.'. OutReason says why not. */
	bool IsValidNodeName(const FString& InName, FString& OutReason);

	/** InBaseName if no other object in Graph has it, else InBaseName_N for the lowest N that is free. */
	FName MakeUniqueNodeName(const UEdGraph& Graph, const FString& InBaseName);

	// Links

	/** Whether Graph's schema would link A and B. OutReason carries the schema's message when it would not. */
	bool CanLink(const UEdGraphPin& A, const UEdGraphPin& B, FString& OutReason);

	/** Links A and B through the schema, so its rules and side effects apply. OutError says why when it refuses. */
	bool TryLink(UEdGraphPin& A, UEdGraphPin& B, FString& OutError);

	// Comments

	/**
	 * Adds a comment box to Graph. Calls Modify on the graph but opens no transaction.
	 * NodeName may be None, for the default object name.
	 */
	UEdGraphNode_Comment* CreateCommentNode(UEdGraph& Graph, const FString& InText, const FVector2f& InPosition, const FVector2f& InSize, const FLinearColor& InColor, FName InNodeName = NAME_None);

	// Struct properties

	/** The text form of a struct value. With Defaults, only the members that differ from them are written. */
	FString ExportStructValue(const UScriptStruct& Struct, const void* Memory, const void* Defaults = nullptr);

	// Python

	/** InValue as a single quoted Python string literal. */
	FString ToPythonString(const FString& InValue);

	/** A list of names as a Python list literal. */
	FString ToPythonList(TConstArrayView<FName> InNames);
}
