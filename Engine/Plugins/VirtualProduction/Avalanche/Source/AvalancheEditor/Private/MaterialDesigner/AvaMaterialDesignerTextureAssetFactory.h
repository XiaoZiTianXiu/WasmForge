// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorFactories/ActorFactory.h"
#include "AvaMaterialDesignerTextureAssetFactory.generated.h"

UCLASS()
class UAvaMaterialDesignerTextureAssetFactory : public UActorFactory
{
	GENERATED_BODY()

	friend class FAvaLevelViewportClient;

public:
	UAvaMaterialDesignerTextureAssetFactory();

	void SetCameraRotation(const FRotator& InRotation);

	//~ Begin UActorFactory
	virtual bool CanCreateActorFrom(const FAssetData& InAssetData, FText& OutErrorMsg) override;
	//~ End UActorFactory

protected:
	bool bFactoryEnabled;
	FRotator CameraRotation;

	//~ Begin UActorFactory
	virtual AActor* SpawnActor(UObject* InAsset, ULevel* InLevel, const FTransform& InTransform, const FActorSpawnParameters& InSpawnParams) override;
	virtual FString GetDefaultActorLabel(UObject* InAsset) const override;
	//~ End UActorFactory
};
