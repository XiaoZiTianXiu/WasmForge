// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Playback/Graph/AvaPlaybackEditorGraph.h"
#include "Playback/AvaPlaybackGraph.h"
#include "Playback/Graph/Nodes/AvaPlaybackEditorGraphNode.h"

UAvaPlaybackGraph* UAvaPlaybackEditorGraph::GetPlaybackGraph() const
{
	return CastChecked<UAvaPlaybackGraph>(GetOuter());
}

UAvaPlaybackEditorGraphNode* UAvaPlaybackEditorGraph::CreatePlaybackEditorGraphNode(TSubclassOf<UAvaPlaybackEditorGraphNode> NewNodeClass, bool bSelectNewNode)
{
	return CastChecked<UAvaPlaybackEditorGraphNode>(CreateNode(NewNodeClass, false, bSelectNewNode));
}
