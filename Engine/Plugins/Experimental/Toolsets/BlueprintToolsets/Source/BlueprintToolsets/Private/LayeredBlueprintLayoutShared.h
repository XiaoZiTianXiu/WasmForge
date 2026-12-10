// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslShared.h from the GraphDsl plugin.
// This is a hand-assembled declaration subset, not a full copy --
// it keeps only the ExecType constant and the two functions the layered
// Blueprint layout path calls. Renamed to avoid symbol and reflection
// collisions when both copies link into one editor. Expected to be dropped
// for the original once that lands, so upstream differences are tracked
// deliberately.
//
// Doc comments referring to upstream code this subset does not take have been
// reworded so they stand alone.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#pragma once

#include "Containers/ArrayView.h"
#include "Templates/Function.h"

#include "LayeredBlueprintLayoutOps.h"

class UEdGraphNode;

namespace UE::EditorToolset::BlueprintLayout
{
	inline constexpr const TCHAR* ExecType = TEXT("Exec");

	bool IsExecPin(const FEditorToolsetLayoutPinInfo& Pin);

	// Geometry fallback when runtime comment-box membership is unavailable.
	TArray<UEdGraphNode*> NodesInBoxRect(const UEdGraphNode* Box,
		TArrayView<UEdGraphNode* const> Nodes,
		TFunctionRef<bool(const UEdGraphNode*)> IsCommentBox);
}
