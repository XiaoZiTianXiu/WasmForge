// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "PoolSpliceParamsBP.h"
#include "genesplicer/GeneSplicerDNAReader.h"

void UPoolSpliceParams::RegisterToSpliceData(USpliceData* SpliceData, const FString& Name, const UGenePoolAsset* GenePoolAsset, URegionAffiliationAsset* Raf)
{
	RegionNames.Reserve(Raf->GetRegionCount());
	for (int16 i = 0u; i < Raf->GetRegionCount(); i++) 
	{
		RegionNames.Add(Raf->GetRegionName(i));
	}
	SpliceData->GetSpliceDataImpl().RegisterGenePool(Name, *Raf->getRegionAffiliationReaderPtr(), GenePoolAsset->GetGenePoolPtr());
	PoolSpliceParams = SpliceData->GetSpliceDataImpl().GetPoolParams(Name);
}

int32 UPoolSpliceParams::GetDNACount() const 
{
	if (!PoolSpliceParams.IsValid()) 
	{
		return 0;
	}
	return PoolSpliceParams->GetDNACount();
}

int32 UPoolSpliceParams::GetRegionCount() const
{
	if (!PoolSpliceParams.IsValid()) 
	{
		return 0;
	}
	return PoolSpliceParams->GetRegionCount();
}

const TArray<FString>& UPoolSpliceParams::GetRegionNames() const
{
	return RegionNames;
}

void UPoolSpliceParams::SetSpliceWeights(int32 DNAStartIndex, const TArray<float>& Weights) 
{
	PoolSpliceParams->SetSpliceWeights(DNAStartIndex, Weights);
}
