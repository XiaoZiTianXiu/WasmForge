// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeHeterogeneousVolumeActorFactoryNode.h"

#include "Components/HeterogeneousVolumeComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeHeterogeneousVolumeActorFactoryNode)

UClass* UInterchangeHeterogeneousVolumeActorFactoryNode::GetObjectClass() const
{
#if WITH_ENGINE
	return AHeterogeneousVolume::StaticClass();
#else
	return nullptr;
#endif
}

bool UInterchangeHeterogeneousVolumeActorFactoryNode::GetCustomVolumetricMaterialUid(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(MaterialDependency, FString)
}

bool UInterchangeHeterogeneousVolumeActorFactoryNode::SetCustomVolumetricMaterialUid(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(MaterialDependency, FString)
}
