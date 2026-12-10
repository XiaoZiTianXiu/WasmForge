// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenePool.h"
#include "PoolSpliceParams.h"
#include "RegionAffiliationReader.h"

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"

class IDNAReader;

namespace gs4
{
class SpliceData;
} // namespace gs4


class GENESPLICERMODULE_API FSpliceData
{
public:
	explicit FSpliceData();

	~FSpliceData();

	FSpliceData(const FSpliceData&) = delete;
	FSpliceData& operator=(const FSpliceData&) = delete;

	FSpliceData(FSpliceData&&);
	FSpliceData& operator=(FSpliceData&&);

	void RegisterGenePool(const FString& name, const FRegionAffiliationReader& RegionAffiliationReader, const TSharedPtr<FGenePool>& GenePool);
	void UnregisterGenePool(const FString& name);
	TSharedPtr<FPoolSpliceParams> GetPoolParams(const FString& name);
	void SetBaseArchetype(TSharedPtr<const IDNAReader> baseArchetype);
private:
	friend class FGeneSplicer;
	gs4::SpliceData* Unwrap() const;

private:
	TUniquePtr<gs4::SpliceData> SpliceDataPtr;
};
