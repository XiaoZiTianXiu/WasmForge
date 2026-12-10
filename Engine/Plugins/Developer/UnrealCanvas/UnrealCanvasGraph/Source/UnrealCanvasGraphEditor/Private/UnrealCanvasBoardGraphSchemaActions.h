// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"

/**
 * "Create a node of this kind here" -- one entry in the graph's right-click palette.
 *
 * The action carries a kind NAME and nothing else. Everything about what that kind is -- its label,
 * its category, its pins, its default params -- is looked up from the manifest at the moment the
 * action fires, so an action built from a stale manifest cannot mint a stale node. That also keeps
 * this file free of node-kind literals, which is the UnrealCanvasGraphEditor tripwire.
 *
 * The minting itself is UnrealCanvasNodeMint's, headless and tested against the real corpus. What is added
 * here is the three things a headless minter cannot do: put the entry in the document, put a node in
 * the graph, and wire it to the pin the user dragged from.
 */
struct FUnrealCanvasSchemaAction_NewNode : public FEdGraphSchemaAction
{
	static FName StaticGetTypeId() { static FName Type("FUnrealCanvasSchemaAction_NewNode"); return Type; }
	virtual FName GetTypeId() const override { return StaticGetTypeId(); }

	FUnrealCanvasSchemaAction_NewNode() = default;

	FUnrealCanvasSchemaAction_NewNode(FName InKind, FText InCategory, FText InMenuDesc, FText InTooltip, FText InKeywords)
		: FEdGraphSchemaAction(MoveTemp(InCategory), MoveTemp(InMenuDesc), MoveTemp(InTooltip), /*Grouping*/ 0,
			MoveTemp(InKeywords))
		, Kind(InKind)
	{
	}

	virtual UEdGraphNode* PerformAction(
		UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode) override;

	/** The manifest kind to mint. The only state this action holds. */
	FName Kind;
};
