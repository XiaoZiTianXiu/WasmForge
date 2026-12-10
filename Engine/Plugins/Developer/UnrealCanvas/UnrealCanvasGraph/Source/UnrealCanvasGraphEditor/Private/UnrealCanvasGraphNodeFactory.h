// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraphUtilities.h"

/**
 * Gives Unreal Canvas nodes their Slate widget.
 *
 * Registered process-wide, which is how the engine's node factories work -- so this must decline
 * everything that is not a Unreal Canvas node, promptly and by type. A factory that answers for a node it
 * does not own would replace the widget of some other editor's graph, and that failure would look
 * like a bug in *that* editor.
 */
struct FUnrealCanvasGraphNodeFactory : public FGraphPanelNodeFactory
{
	virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* Node) const override;
};
