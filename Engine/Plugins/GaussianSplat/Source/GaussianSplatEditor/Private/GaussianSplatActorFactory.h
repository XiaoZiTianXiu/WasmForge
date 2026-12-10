// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ActorFactories/ActorFactory.h"

#include "GaussianSplatActorFactory.generated.h"

UCLASS(config = Editor, collapsecategories, hidecategories = Object)
class UGaussianSplatActorFactory : public UActorFactory
{
	GENERATED_BODY()

public:
	UGaussianSplatActorFactory();

	// BEGIN: UActorFactory Impl
	virtual bool CanCreateActorFrom(const FAssetData& AssetData, FText& OutErrorMsg) override;
	virtual void PostSpawnActor(UObject* Asset, AActor* NewActor) override;
	virtual void PostPlaceAsset(TArrayView<const FTypedElementHandle> InHandles, const FAssetPlacementInfo& InPlacementInfo, const FPlacementOptions& InPlacementOptions) override;
	virtual UObject* GetAssetFromActorInstance(AActor* Instance) override;
	// END: UActorFactory Impl
};
