// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeSpecularProfileFactoryNode.h"
#include "Engine/SpecularProfile.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeSpecularProfileFactoryNode)

FString UInterchangeSpecularProfileFactoryNode::GetTypeName() const
{
	return TEXT("SpecularProfileFactoryNode");
}

UClass* UInterchangeSpecularProfileFactoryNode::GetObjectClass() const
{
	return USpecularProfile::StaticClass();
}

bool UInterchangeSpecularProfileFactoryNode::SetCustomFormat(ESpecularProfileFormat AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(Format, ESpecularProfileFormat);
}

bool UInterchangeSpecularProfileFactoryNode::GetCustomFormat(ESpecularProfileFormat& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(Format, ESpecularProfileFormat);
}

bool UInterchangeSpecularProfileFactoryNode::GetCustomTexture(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(Texture, FString);
}

bool UInterchangeSpecularProfileFactoryNode::SetCustomTexture(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(Texture, FString)
}
