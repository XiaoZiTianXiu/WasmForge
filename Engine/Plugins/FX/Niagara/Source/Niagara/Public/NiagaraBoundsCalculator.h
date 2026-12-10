// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "NiagaraModule.h"
#include "NiagaraDataSet.h"

class FNiagaraBoundsCalculator
{
public:
	virtual ~FNiagaraBoundsCalculator() = default;
	void InitAccessors(const FNiagaraDataSet& DataSet) { InitAccessors(&DataSet.GetCompiledData()); }
	virtual void InitAccessors(const FNiagaraDataSetCompiledData* CompiledData) = 0;
	virtual FBox CalculateBounds(const FTransform& SystemTransform, const FNiagaraDataSet& DataSet, const int32 NumInstances) const = 0;
};
