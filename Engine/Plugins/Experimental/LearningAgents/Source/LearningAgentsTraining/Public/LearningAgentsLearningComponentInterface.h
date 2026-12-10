// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "LearningAgentsLearningComponentInterface.generated.h"

/**
 */
UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint), BlueprintType)
class ULearningAgentsLearningComponentInterface : public UInterface
{
	GENERATED_BODY()
};

class ILearningAgentsLearningComponentInterface
{
	GENERATED_BODY()

public:
	/** Initializes the component at the start of training. */
	UFUNCTION(BlueprintCallable, Category = "LearningAgents")
	virtual void InitializeLearningComponent() = 0;

	/** Resets the component for a new training episode. */
	UFUNCTION(BlueprintCallable, Category = "LearningAgents")
	virtual void ResetLearningComponent() = 0;
};
