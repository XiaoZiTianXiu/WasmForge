// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "WorldPartition/ActorPartition/PartitionActorDesc.h"

/**
 * ActorDesc for LandscapeActors.
 */
class FLandscapeActorDesc : public FPartitionActorDesc
{
public:
	ENGINE_API virtual void Init(const AActor* InActor) override;
	ENGINE_API virtual bool Equals(const FWorldPartitionActorDesc* Other) const override;
	ENGINE_API virtual const FGuid& GetSceneOutlinerParent() const override;

protected:
	virtual uint32 GetSizeOf() const override { return sizeof(FLandscapeActorDesc); }
	ENGINE_API virtual void Serialize(FArchive& Ar) override;

private:
	FGuid LandscapeActorGuid;
};
#endif
