// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Stateless/Modules/NiagaraStatelessModule_CurlNoiseForce.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraStatelessModule_CurlNoiseForce)

void UNiagaraStatelessModule_CurlNoiseForce::BuildEmitterData(const FNiagaraStatelessEmitterDataBuildContext& BuildContext) const
{
	if (!IsModuleEnabled())
	{
		return;
	}

	NiagaraStateless::FPhysicsBuildData& PhysicsBuildData = BuildContext.GetTransientBuildData<NiagaraStateless::FPhysicsBuildData>();
	PhysicsBuildData.bNoiseEnabled		= true;
	PhysicsBuildData.NoiseStrength		= NoiseStrength;
	PhysicsBuildData.NoiseFrequency		= NoiseFrequency;
	PhysicsBuildData.NoiseFieldOffset	= bBiasNoiseFieldEnabled ? BiasNoiseField.CalculateRange() : FNiagaraStatelessRangeVector3(FVector3f::ZeroVector);
}
