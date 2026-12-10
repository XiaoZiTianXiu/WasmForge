// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::BlueprintDsl
{
	class FBlueprintDslOps;

	/** Lay out a Blueprint graph with the shared layered engine. PinnedPaths never move;
	 *  RestrictIslandOf limits layout to one entry island anchored at AnchorPos. */
	bool LayoutGraph(FBlueprintDslOps& Ops, UEdGraph* Graph,
		const TArray<UEdGraphNode*>& EntryNodesInBandOrder, const TSet<FString>& PinnedPaths,
		UEdGraphNode* RestrictIslandOf, const TOptional<FIntPoint>& AnchorPos, FString& OutError);
}
