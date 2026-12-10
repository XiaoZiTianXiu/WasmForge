// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslShared.cpp from the GraphDsl plugin.
// This is a two-function body subset, not a full copy -- it
// keeps only IsExecPin and NodesInBoxRect, the two helpers the layered
// Blueprint layout path calls. Renamed to avoid symbol and reflection
// collisions when both copies link into one editor. Expected to be dropped
// for the original once that lands, so upstream differences are tracked
// deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#include "LayeredBlueprintLayoutShared.h"

#include "EdGraph/EdGraphNode.h"

namespace UE::EditorToolset::BlueprintLayout
{
	bool IsExecPin(const FEditorToolsetLayoutPinInfo& Pin)
	{
		return Pin.TypeId.Equals(ExecType, ESearchCase::CaseSensitive);
	}

	TArray<UEdGraphNode*> NodesInBoxRect(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> Nodes,
		TFunctionRef<bool(const UEdGraphNode*)> IsCommentBox)
	{
		const int32 Left = Box->NodePosX;
		const int32 Top = Box->NodePosY;
		const int32 Right = Left + Box->NodeWidth;
		const int32 Bottom = Top + Box->NodeHeight;
		TArray<UEdGraphNode*> Members;
		for (UEdGraphNode* Node : Nodes)
		{
			if (IsCommentBox(Node))
			{
				continue;
			}
			if (Left <= Node->NodePosX && Node->NodePosX <= Right
				&& Top <= Node->NodePosY && Node->NodePosY <= Bottom)
			{
				Members.Add(Node);
			}
		}
		return Members;
	}
}
