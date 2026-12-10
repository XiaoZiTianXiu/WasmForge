// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CRSimContainer.generated.h"

USTRUCT(meta = (Abstract))
struct FCRSimContainer
{
	GENERATED_BODY()

	FCRSimContainer()
	{
		TimeStep = 1.f / 60.f;
		AccumulatedTime = 0.f;
		TimeLeftForStep = 0.f;
	}
	virtual ~FCRSimContainer() = default;

	/**
	 * The time step used by this container
	 */
	UPROPERTY()
	float TimeStep;

	/**
	 * The time step used by this container
	 */
	UPROPERTY()
	float AccumulatedTime;

	/**
	 * The time left until the next step
	 */
	UPROPERTY()
	float TimeLeftForStep;

	virtual void Reset();
	virtual void ResetTime();
	virtual void StepVerlet(float InDeltaTime, float InBlend);
	virtual void StepSemiExplicitEuler(float InDeltaTime);

protected:
	virtual void CachePreviousStep() {};
	virtual void IntegrateVerlet(float InBlend) {};
	virtual void IntegrateSemiExplicitEuler() {};
};
