// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	ParticleModuleVectorFieldRotation: Random initial rotation for local
		vector fields.
==============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Particles/VectorField/ParticleModuleVectorFieldBase.h"
#include "ParticleModuleVectorFieldRotation.generated.h"

UCLASS(editinlinenew, hidecategories=Object, meta=(DisplayName = "VF Init Rotation"))
class UParticleModuleVectorFieldRotation : public UParticleModuleVectorFieldBase
{
	GENERATED_UCLASS_BODY()

	/** Minimum initial rotation applied to the local vector field. */
	UPROPERTY(EditAnywhere, Category=VectorField)
	FVector MinInitialRotation;

	/** Maximum initial rotation applied to the local vector field. */
	UPROPERTY(EditAnywhere, Category=VectorField)
	FVector MaxInitialRotation;


	//~ Begin UParticleModule Interface
	virtual void CompileModule(struct FParticleEmitterBuildInfo& EmitterInfo) override;
	//~ Begin UParticleModule Interface
};

