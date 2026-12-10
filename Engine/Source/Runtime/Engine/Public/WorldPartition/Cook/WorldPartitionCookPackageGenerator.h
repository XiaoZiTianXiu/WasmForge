// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
struct FWorldPartitionCookPackage;
class IWorldPartitionCookPackageContext;
class UWorldPartitionRuntimeCell;
#endif

class IWorldPartitionCookPackageGenerator
{
#if WITH_EDITOR
public:
	virtual ~IWorldPartitionCookPackageGenerator() = default;

	virtual bool GatherPackagesToCook(IWorldPartitionCookPackageContext& CookContext) = 0;
	virtual bool PrepareGeneratorPackageForCook(IWorldPartitionCookPackageContext& CookContext, TArray<UPackage*>& OutModifiedPackages) { return true; }
	virtual bool PopulateGeneratorPackageForCook(IWorldPartitionCookPackageContext& CookContext, const TArray<FWorldPartitionCookPackage*>& InPackagesToCook, TArray<UPackage*>& OutModifiedPackages) = 0;
	virtual bool PopulateGeneratedPackageForCook(IWorldPartitionCookPackageContext& CookContext, const FWorldPartitionCookPackage& InPackageToCook, TArray<UPackage*>& OutModifiedPackages) = 0;
	virtual UWorldPartitionRuntimeCell* GetCellForPackage(const FWorldPartitionCookPackage& PackageToCook) const = 0;
#endif
};
