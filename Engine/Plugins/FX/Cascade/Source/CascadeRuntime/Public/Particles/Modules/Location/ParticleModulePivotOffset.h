// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Particles/Location/ParticleModuleLocationBase.h"
#include "ParticleModulePivotOffset.generated.h"

class UParticleLODLevel;

UCLASS(editinlinenew, hidecategories=Object, DisplayName="Pivot Offset", MinimalAPI)
class UParticleModulePivotOffset : public UParticleModuleLocationBase
{
	GENERATED_UCLASS_BODY()

	/** Offset applied in UV space to the particle vertex positions. Defaults to (0.5,0.5) putting the pivot in the centre of the partilce. */
	UPROPERTY(EditAnywhere, Category=PivotOffset)
	FVector2D PivotOffset;

	/** Initializes the default values for this property */
	CASCADERUNTIME_API void InitializeDefaults();

	//Begin UObject Interface
	CASCADERUNTIME_API virtual void PostInitProperties() override;
	//End UObject Interface

	//Begin UParticleModule Interface
	CASCADERUNTIME_API virtual void CompileModule( struct FParticleEmitterBuildInfo& EmitterInfo ) override;
	//End UParticleModule Interface

#if WITH_EDITOR
	CASCADERUNTIME_API virtual bool IsValidForLODLevel(UParticleLODLevel* LODLevel, FString& OutErrorString) override;
#endif

};



