// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MeshPartitionMeshSkirt.h"
#include "MeshPartitionTransformer.h"

#include "MeshPartitionSkirtTransformer.generated.h"

#define UE_API MESHPARTITIONEDITOR_API

namespace UE::MeshPartition
{

/**
 * Deprecated no-op transformer. Use FStaticMeshTransformer mesh skirt settings instead.
 */
USTRUCT(MinimalAPI)
struct FMeshSkirtTransformer : public MeshPartition::FTransformer
{
	GENERATED_BODY()

public:
	UE_API virtual bool Execute(MeshPartition::FTransformerContext& InTransformerContext) const override;

	UE_API virtual void GatherDependencies(MeshPartition::IDependencyInterface& InDependencies) const override;

private:

	// Distance to offset the skirt vertices from the boundary, in the local plane of the boundary
	UPROPERTY(EditAnywhere, Category="MeshSkirt", meta = (ClampMin = 0))
	float Width = 10.f;

	// Amount to push down the offset vertices
	UPROPERTY(EditAnywhere, Category="MeshSkirt", meta = (ClampMin = 0))
	float PushDown = 10.f;

	// Method to choose the direction to push offset vertices
	UPROPERTY(EditAnywhere, Category="MeshSkirt")
	EMeshSkirtDirectionMethod PushMethod = EMeshSkirtDirectionMethod::VertexNormal;

	// Direction to push the offset skirt vertices, if using a fixed direction Push Method
	UPROPERTY(EditAnywhere, Category = "MeshSkirt", meta = (EditCondition = "PushMethod==EMeshSkirtDirectionMethod::FixedDirection"))
	FVector PushDirection = FVector(0, 0, -1);

	// Consider vertices closer than this distance to be the same for purposes of boundary walking
	UPROPERTY(EditAnywhere, Category = "MeshSkirt", AdvancedDisplay, meta = (ClampMin = 0))
	float VertexSnapTolerance = UE_SMALL_NUMBER;

	// Do not add skirts to boundaries with perimeter smaller than this (to skip mesh boundaries that are not section boundaries)
	UPROPERTY(EditAnywhere, Category = "MeshSkirt", AdvancedDisplay, meta = (ClampMin = 0))
	float BoundaryMinPerimeter = 1000.f;

};

} // namespace UE::MeshPartition

#undef UE_API
