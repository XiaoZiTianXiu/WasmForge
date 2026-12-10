// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "WorldPartition/WorldPartitionRuntimeCellTransformer.h"
#include "MeshPartitionRuntimeCellTransformer.generated.h"

class IAssetRegistry;

namespace UE::MeshPartition
{
struct FMeshPartitionWorldUpdater;

UCLASS()
class URuntimeCellTransformer : public UWorldPartitionRuntimeCellTransformer
{
	GENERATED_UCLASS_BODY()

#if WITH_EDITOR
public:
	virtual void PreTransform(ULevel* InLevel) override;
	virtual void Transform(ULevel* InLevel) override;
	virtual void PostTransform(ULevel* InLevel) override;
#endif

#if WITH_EDITORONLY_DATA
private:

	TSharedPtr<FMeshPartitionWorldUpdater> WorldUpdater;

	int32 CellsPreTransformed = 0;
	int32 CellsTransformed = 0;
	int32 CellsPostTransformed = 0;
#endif
};
} // namespace UE::MeshPartition