// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MeshPartitionWaterModifier.h"
#include "MeshPartitionOceanModifier.generated.h"

namespace UE::MeshPartition
{

UCLASS(MinimalAPI, meta = (BlueprintSpawnableComponent))
class UOceanModifier : public MeshPartition::UWaterModifier
{
	GENERATED_BODY()
public:
	// Begin MeshPartition::UModifierComponent Implementation
	virtual TSharedPtr<const MeshPartition::IModifierBackgroundOp> CreateBackgroundOp(const MeshPartition::EBuildType InBuildType) const override;
	// End MeshPartition::UModifierComponent Implementation
};

} // namespace UE::MeshPartition