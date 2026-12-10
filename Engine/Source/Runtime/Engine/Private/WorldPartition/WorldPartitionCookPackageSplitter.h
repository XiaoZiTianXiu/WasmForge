// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "WorldCookPackageSplitter.h"
#include "WorldPartition/Cook/WorldPartitionCookPackageContext.h"

class FWorldPartitionCookPackageSplitter : public FWorldCookPackageSplitter::ISubSplitter
{
public:
	//~Begin FWorldCookPackageSplitter::ISubSplitter interface
	virtual TArray<ICookPackageSplitter::FGeneratedPackage> GetGenerateList(const UPackage* OwnerPackage) override;
	virtual TOptional<bool> RequiresEmptyPackageBeforePopulate(const UPackage* Package) override;
	virtual bool PopulateGeneratedPackage(ICookPackageSplitter::FPopulateContext& PopulateContext) override;
	virtual bool PopulateGeneratorPackage(ICookPackageSplitter::FPopulateContext& PopulateContext) override;
	virtual TOptional<bool> SkipSaveGeneratorPackage(const UPackage* OwnerPackage) override;
	virtual void Teardown(ICookPackageSplitter::ETeardown Status) override;
	//~End FWorldCookPackageSplitter::ISubSplitter interface

private:
	void BuildPackagesToGenerateList(TArray<ICookPackageSplitter::FGeneratedPackage>& PackagesToGenerate) const;
	
	UWorld* World = nullptr;
	FWorldPartitionCookPackageContext CookContext;
};

#endif