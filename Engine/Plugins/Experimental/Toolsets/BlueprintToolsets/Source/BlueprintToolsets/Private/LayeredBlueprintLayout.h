// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslLayout.h from the GraphDsl plugin.
// Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#pragma once

#include "CoreMinimal.h"

class UEdGraph;
class UEdGraphNode;
class FEditorToolsetLayoutOps;

namespace UE::EditorToolset::BlueprintLayout
{
	/** Lay out a Blueprint graph with the shared layered engine. PinnedPaths never move;
	 *  RestrictIslandOf limits layout to one entry island anchored at AnchorPos. */
	bool LayoutGraph(FEditorToolsetLayoutOps& Ops, UEdGraph* Graph,
		const TArray<UEdGraphNode*>& EntryNodesInBandOrder, const TSet<FString>& PinnedPaths,
		UEdGraphNode* RestrictIslandOf, const TOptional<FIntPoint>& AnchorPos, FString& OutError);
}
