// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorFactories/ActorFactory.h"
#include "AvaTextActorFactory.generated.h"

UCLASS()
class UAvaTextActorFactory : public UActorFactory
{
	GENERATED_BODY()

public:
	UAvaTextActorFactory();

	//~ Begin UActorFactory
	virtual void PostSpawnActor(UObject* InAsset, AActor* InNewActor) override;
	virtual void PostPlaceAsset(TArrayView<const FTypedElementHandle> InHandle, const FAssetPlacementInfo& InPlacementInfo, const FPlacementOptions& InPlacementOptions) override;
	//~ End UActorFactory
};
