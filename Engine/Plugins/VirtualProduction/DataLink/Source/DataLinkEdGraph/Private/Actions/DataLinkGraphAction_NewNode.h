// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphSchema.h"
#include "Templates/SubclassOf.h"
#include "DataLinkGraphAction_NewNode.generated.h"

class UDataLinkNode;

USTRUCT()
struct FDataLinkGraphAction_NewNode : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	FDataLinkGraphAction_NewNode() = default;

protected:
	virtual TSubclassOf<UDataLinkNode> GetNodeClass() const
	{
		return nullptr;
	}

	struct FConfigContext
	{
		UDataLinkNode* TemplateNode;
		UEdGraphPin* SourcePin;
	};
	virtual void ConfigureNode(const FConfigContext& InContext) const
	{
	}

	//~ Begin FEdGraphSchemaAction
	virtual UEdGraphNode* PerformAction(UEdGraph* InParentGraph, UEdGraphPin* InSourcePin, const FVector2f& InLocation, bool bInSelectNewNode = true) override;
	//~ End FEdGraphSchemaAction
};
