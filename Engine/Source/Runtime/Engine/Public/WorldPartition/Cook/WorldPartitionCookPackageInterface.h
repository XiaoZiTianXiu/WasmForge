// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreFwd.h"
#include "UObject/Interface.h"
#include "WorldPartitionCookPackage.h"
#include "WorldPartitionCookPackageInterface.generated.h"

class UExternalDataLayerAsset;
class IWorldPartitionCookPackageContext;

UINTERFACE(MinimalAPI)
class UWorldPartitionCookPackageObject : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IWorldPartitionCookPackageObject
{
	GENERATED_IINTERFACE_BODY()

public:
#if WITH_EDITOR
	virtual bool IsLevelPackage() const = 0;
	virtual const UExternalDataLayerAsset* GetExternalDataLayerAsset() const = 0;
	virtual FString GetPackageNameToCreate() const = 0;
	virtual FWorldPartitionPackageHash GetGenerationHash() const = 0;
	virtual bool OnPrepareGeneratorPackageForCook(TArray<UPackage*>& OutModifiedPackages) = 0;
	virtual bool OnPopulateGeneratorPackageForCook(const IWorldPartitionCookPackageContext& InCookContext, UPackage* InPackage) = 0;
	virtual bool OnPopulateGeneratedPackageForCook(const IWorldPartitionCookPackageContext& InCookContext, UPackage* InPackage, TArray<UPackage*>& OutModifiedPackages) = 0;
#endif
};