// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldPartition/WorldPartitionActorDesc.h"
#include "WorldPartition/HLOD/HLODSourceCellPlaceholderActor.h"

#if WITH_EDITOR
class FHLODSourceCellPlaceholderActorDesc : public FWorldPartitionActorDesc
{
public:
	virtual void Init(const AActor* InActor) override;
	virtual bool Equals(const FWorldPartitionActorDesc* Other) const override;
	const FGuid& GetHLODActorGuid() const;
	EHLODSourceCellPlaceholderType GetPlaceholderType() const;

protected:
	virtual uint32 GetSizeOf() const override;
	virtual void Serialize(FArchive& Ar) override;

	FGuid HLODActorGuid;
	EHLODSourceCellPlaceholderType PlaceholderType = EHLODSourceCellPlaceholderType::None;
};
#endif
