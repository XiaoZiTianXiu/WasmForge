// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FixedFrameRateCustomTimeStep.h"
#include "DisplayClusterConfigurationTypes_TimeManagement.generated.h"


/**
 * Base class for any nDisplay custom time step implementations.
 */
UCLASS(Abstract, EditInlineNew, DefaultToInstanced)
class DISPLAYCLUSTERCONFIGURATION_API UDisplayClusterCustomTimeStepBase
	: public UFixedFrameRateCustomTimeStep
{
	GENERATED_BODY()

public:

	//~ Begin UFixedFrameRateCustomTimeStep
	virtual FFrameRate GetFixedFrameRate() const override PURE_VIRTUAL(UDisplayClusterCustomTimeStepBase::GetFixedFrameRate, return FFrameRate(););
	//~ End UFixedFrameRateCustomTimeStep
};


/**
 * nDisplay time management configuration. Keeps all nDisplay time management settings.
 */
USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationTimeManagement
{
	GENERATED_BODY()

public:

	/** Default constructor. */
	FDisplayClusterConfigurationTimeManagement();

public:

	/** Forces the use of this time step, overriding any currently configured time step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Management", meta = (DisplayName = "Force Override Default"))
	bool bForceOverride;

	/** Custom time step to use. */
	UPROPERTY(Instanced, EditAnywhere, BlueprintReadWrite, Category = "Time Management", meta = (DisplayName = "Time Step"))
	TObjectPtr<UDisplayClusterCustomTimeStepBase> TimeStep;
};
