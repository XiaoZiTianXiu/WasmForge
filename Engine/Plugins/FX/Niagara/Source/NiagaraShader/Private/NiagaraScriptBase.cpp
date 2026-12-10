// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraScriptBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraScriptBase)

UNiagaraScriptBase::UNiagaraScriptBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FSimulationStageMetaData::FSimulationStageMetaData()
	: bWritesParticles(0)
	, bPartialParticleUpdate(0)
	, bParticleIterationStateEnabled(0)
	, bGpuIndirectDispatch(0)
{
}

