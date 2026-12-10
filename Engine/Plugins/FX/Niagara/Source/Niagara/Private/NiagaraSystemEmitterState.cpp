// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraSystemEmitterState.h"
#include "NiagaraCustomVersion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraSystemEmitterState)

#if WITH_EDITORONLY_DATA
void FNiagaraEmitterStateData::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading() && Ar.CustomVer(FNiagaraCustomVersion::GUID) < FNiagaraCustomVersion::EmitterStateAddLoopDelayEnabled)
	{
		const FNiagaraStatelessRangeFloat LoopDelayRange = LoopDelay.CalculateRange();
		if ( LoopDelayRange.ParameterOffset != INDEX_NONE || !FMath::IsNearlyZero(LoopDelayRange.Min) || !FMath::IsNearlyZero(LoopDelayRange.Max) )
		{
			bLoopDelayEnabled = true;
		}
	}
}
#endif
