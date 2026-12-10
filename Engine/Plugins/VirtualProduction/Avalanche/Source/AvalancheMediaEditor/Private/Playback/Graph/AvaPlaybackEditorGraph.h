// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraph.h"
#include "Templates/SubclassOf.h"
#include "AvaPlaybackEditorGraph.generated.h"

class UAvaPlaybackGraph;
class UAvaPlaybackEditorGraphNode;

UCLASS()
class UAvaPlaybackEditorGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	UAvaPlaybackGraph* GetPlaybackGraph() const;
	
	UAvaPlaybackEditorGraphNode* CreatePlaybackEditorGraphNode(TSubclassOf<UAvaPlaybackEditorGraphNode> NewNodeClass
		, bool bSelectNewNode = true);
};
