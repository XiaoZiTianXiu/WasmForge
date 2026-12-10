// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EnvironmentQuery/EnvQueryContext.h"
#include "EnvQueryContext_MoveGoal.generated.h"

/**
 *  Simple EnvQueryContext that returns a Unit's current movement goal location
 */
UCLASS()
class TP_TOPDOWN_API UEnvQueryContext_MoveGoal : public UEnvQueryContext
{
	GENERATED_BODY()
	
	/** Provides context data to the query instance */
	virtual void ProvideContext(FEnvQueryInstance& QueryInstance, FEnvQueryContextData& ContextData) const override;
};
