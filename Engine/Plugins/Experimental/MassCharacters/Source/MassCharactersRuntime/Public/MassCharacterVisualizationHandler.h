// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "InstanceDataTypes.h"
#include "WorldConditionQuery.h"
#include "WorldConditionSchema.h"
#include "MassCharacterTypes.h"

#include "MassCharacterVisualizationHandler.generated.h"

class UChooserTable;
class UMassCharacterComponent;
class UMassCharacterSubsystem;
class UMeshComponent;
class USkinnedAsset;


#define UE_API MASSCHARACTERSRUNTIME_API

UCLASS(MinimalAPI, Abstract)
class UMassCharacterVisualizationHandler : public UObject
{
	GENERATED_BODY()

public:	

	virtual FMassCharacterVisualizationKey GetVisualizationDataForActor(AActor* TargetActor) const  { return FMassCharacterVisualizationKey(); }
};

UCLASS(MinimalAPI, Abstract, Blueprintable)
class UMassCharacterVisualizationHandler_BP : public UMassCharacterVisualizationHandler
{
	GENERATED_BODY()
public:
	virtual FMassCharacterVisualizationKey GetVisualizationDataForActor(AActor* TargetActor) const override
	{
		return BP_GetVisualizationDataForActor(TargetActor);
	}

	UFUNCTION(BlueprintPure, Category = "Mass|Character", meta = (DisplayName = "Make Visualization Key"))
	static FMassCharacterVisualizationKey MakeVisualizationKey(const UObject* KeyData)
	{
		return FMassCharacterVisualizationKey(KeyData);
	}

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "Mass|Character")
	FMassCharacterVisualizationKey BP_GetVisualizationDataForActor(AActor* TargetActor) const;
};

UCLASS(MinimalAPI, Abstract)
class UMassCharacterVisualizationHandler_ISKM : public UMassCharacterVisualizationHandler
{
	GENERATED_BODY()

public:	

	virtual FMassCharacterVisualizationKey GetVisualizationDataForActor(AActor* TargetActor) const override { return FMassCharacterVisualizationKey(); }
	
};


UCLASS(MinimalAPI, Abstract)
class UMassCharacterVisualizationHandler_VAT : public UMassCharacterVisualizationHandler
{
	GENERATED_BODY()

public:	

	virtual FMassCharacterVisualizationKey GetVisualizationDataForActor(AActor* TargetActor) const override { return FMassCharacterVisualizationKey(); }
};

#undef UE_API
