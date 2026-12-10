// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeMaterialReferenceNode.h"

#include "InterchangeShaderGraphNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeMaterialReferenceNode)

FString UInterchangeMaterialReferenceNode::GetTypeName() const
{
	return TEXT("MaterialReferenceNode");
}

bool UInterchangeMaterialReferenceNode::GetCustomContentPath(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(ContentPath, FString);
}

bool UInterchangeMaterialReferenceNode::SetCustomContentPath(const FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(ContentPath, FString);
}

