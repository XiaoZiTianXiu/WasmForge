// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeLevelInstanceActorFactoryNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeLevelInstanceActorFactoryNode)

bool UInterchangeLevelInstanceActorFactoryNode::GetCustomLevelReference(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(LevelReference, FString);
}

bool UInterchangeLevelInstanceActorFactoryNode::SetCustomLevelReference(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(LevelReference, FString);
}
