// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeGroomComponentFactoryNode.h"

#include "GroomComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeGroomComponentFactoryNode)

FString UInterchangeGroomComponentFactoryNode::GetTypeName() const
{
	return TEXT("UInterchangeGroomComponentFactoryNode");
}

UClass* UInterchangeGroomComponentFactoryNode::GetObjectClass() const
{
	return UGroomComponent::StaticClass();
}

bool UInterchangeGroomComponentFactoryNode::GetGroomDependencyUid(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(GroomUid, FString);
}

bool UInterchangeGroomComponentFactoryNode::SetGroomDependencyUid(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(GroomUid, FString);
}

bool UInterchangeGroomComponentFactoryNode::GetGroomBindingDependencyUid(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(GroomBindingUid, FString);
}

bool UInterchangeGroomComponentFactoryNode::SetGroomBindingDependencyUid(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(GroomBindingUid, FString);
}
