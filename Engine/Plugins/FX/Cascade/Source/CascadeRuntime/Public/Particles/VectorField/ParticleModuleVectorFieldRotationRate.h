// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	ParticleModuleVectorFieldRotationRate: Rotation rate for vector fields.
==============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Particles/VectorField/ParticleModuleVectorFieldBase.h"
#include "ParticleModuleVectorFieldRotationRate.generated.h"

UCLASS(editinlinenew, hidecategories=Object, meta=(DisplayName = "VF Rotation Rate"), MinimalAPI)
class UParticleModuleVectorFieldRotationRate : public UParticleModuleVectorFieldBase
{
	GENERATED_UCLASS_BODY()

	/** Constant rotation rate applied to the local vector field. */
	UPROPERTY(EditAnywhere, Category=VectorField)
	FVector RotationRate;


	//~ Begin UParticleModule Interface
	virtual void CompileModule(struct FParticleEmitterBuildInfo& EmitterInfo) override;
	//~ Begin UParticleModule Interface
};

