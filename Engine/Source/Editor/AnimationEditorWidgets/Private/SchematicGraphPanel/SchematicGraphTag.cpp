// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "SchematicGraphPanel/SchematicGraphTag.h"
#include "SchematicGraphPanel/SchematicGraphNode.h"
#include "SchematicGraphPanel/SchematicGraphStyle.h"

#define LOCTEXT_NAMESPACE "SchematicGraphTag"

FSchematicGraphTag::FSchematicGraphTag()
{
	static const FSlateBrush* CircleBrush = FSchematicGraphStyle::Get().GetBrush( "Schematic.Tag.Background");
	BackgroundBrush = CircleBrush;
}

const FSchematicGraphNode* FSchematicGraphTag::GetNode() const
{
	return Node;
}

ESchematicGraphVisibility::Type FSchematicGraphGroupTag::GetVisibility() const
{
	if(const FSchematicGraphNode* GroupNode = Cast<FSchematicGraphNode>(GetNode()))
	{
		return GroupNode->GetNumChildNodes() == 0 ? ESchematicGraphVisibility::Hidden : ESchematicGraphVisibility::Visible;
	}
	return Super::GetVisibility();
}

FText FSchematicGraphGroupTag::GetLabel() const
{
	if(const FSchematicGraphNode* GroupNode = Cast<FSchematicGraphNode>(GetNode()))
	{
		return FText::FromString(FString::FromInt(GroupNode->GetNumChildNodes()));
	}
	return Super::GetLabel();
}

#undef LOCTEXT_NAMESPACE

#endif