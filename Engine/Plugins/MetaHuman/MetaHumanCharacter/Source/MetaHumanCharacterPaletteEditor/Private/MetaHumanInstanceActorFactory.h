// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorFactories/ActorFactory.h"
#include "MetaHumanInstanceActorFactory.generated.h"

class AActor;
class FText;
class UObject;
struct FAssetData;

/**
 * Allows a MetaHuman Instance asset to be dragged from the Content Browser into a level viewport 
 * to spawn the appropriate actor.
 */
UCLASS(MinimalAPI, config=Editor)
class UMetaHumanInstanceActorFactory : public UActorFactory
{
	GENERATED_UCLASS_BODY()

protected:
	//~ Begin UActorFactory Interface
	virtual UClass* GetDefaultActorClass(const FAssetData& AssetData) override;
	virtual void PostSpawnActor(UObject* Asset, AActor* NewActor) override;
	virtual UObject* GetAssetFromActorInstance(AActor* ActorInstance) override;
	virtual bool CanCreateActorFrom(const FAssetData& AssetData, FText& OutErrorMsg) override;
	//~ End UActorFactory Interface
};
