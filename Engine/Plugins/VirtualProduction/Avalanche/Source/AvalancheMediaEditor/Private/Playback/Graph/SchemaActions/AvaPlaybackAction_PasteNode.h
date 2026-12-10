// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphSchema.h"
#include "AvaPlaybackAction_PasteNode.generated.h"

USTRUCT()
struct FAvaPlaybackAction_PasteNode : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	FAvaPlaybackAction_PasteNode() = default;

	FAvaPlaybackAction_PasteNode(FText InNodeCategory, FText InMenuDesc, FText InToolTip, const int32 InGrouping)
		: FEdGraphSchemaAction(MoveTemp(InNodeCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
	{
	}

	//FEdGraphSchemaAction Interface
	virtual UEdGraphNode* PerformAction(class UEdGraph* ParentGraph
		, UEdGraphPin* FromPin
		, const FVector2f& Location
		, bool bSelectNewNode = true) override;
	//~FEdGraphSchemaAction Interface
};
