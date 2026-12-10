// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "LayeredBlueprintLayoutLibrary.generated.h"

class UEdGraph;
class UEdGraphNode;

/** Script entry point to the layered Blueprint graph layout. */
UCLASS(MinimalAPI)
class UEditorToolsetBlueprintLayoutLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Lay out Graph with the layered engine, writing new node positions and rebuilding the
	 * comment boxes whose members moved.
	 *
	 * @param EntryNodesInBandOrder Entry nodes in the top-to-bottom order their islands
	 *        should band. Islands with no listed entry are placed after those that have one.
	 * @param PinnedNodePaths Path names of nodes that must keep their current position.
	 *        A pinned node steers placement and acts as an obstacle, but anchors no layering.
	 * @param RestrictToIslandOf When set, lay out only the connected component containing
	 *        this node and leave every other island untouched.
	 * @return Empty when the layout was applied; otherwise the reason it could not be.
	 */
	UFUNCTION(BlueprintCallable, Category = "EditorToolset")
	static FString ArrangeGraphLayered(UEdGraph* Graph,
		const TArray<UEdGraphNode*>& EntryNodesInBandOrder,
		const TArray<FString>& PinnedNodePaths,
		UEdGraphNode* RestrictToIslandOf);
};
