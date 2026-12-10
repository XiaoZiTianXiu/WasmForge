// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeDecalMaterialFactoryNode.h"
#include "Materials/MaterialInstanceConstant.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeDecalMaterialFactoryNode)

UClass* UInterchangeDecalMaterialFactoryNode::GetObjectClass() const
{
#if WITH_ENGINE
	return UMaterialInstanceConstant::StaticClass();
#else
	return nullptr;
#endif
}

bool UInterchangeDecalMaterialFactoryNode::GetCustomDiffuseTexturePath(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(DiffuseTexturePath, FString);
}

bool UInterchangeDecalMaterialFactoryNode::SetCustomDiffuseTexturePath(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(DiffuseTexturePath, FString);
}

bool UInterchangeDecalMaterialFactoryNode::GetCustomNormalTexturePath(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(NormalTexturePath, FString);
}

bool UInterchangeDecalMaterialFactoryNode::SetCustomNormalTexturePath(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(NormalTexturePath, FString);
}
