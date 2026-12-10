// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "MeshPartitionComponentBackedTarget.generated.h"

namespace UE::MeshPartition
{
UINTERFACE(MinimalAPI)
class UMeshPartitionComponentBackedTarget : public UInterface
{
	GENERATED_BODY()
};

class IMeshPartitionComponentBackedTarget 
{
	GENERATED_BODY()
public:
};
} // namespace UE::MeshPartition