// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionComponent.h"

namespace UE::MeshPartition
{
// Sets default values for this component's properties
UMeshPartitionComponent::UMeshPartitionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}
} // namespace UE::MeshPartition
