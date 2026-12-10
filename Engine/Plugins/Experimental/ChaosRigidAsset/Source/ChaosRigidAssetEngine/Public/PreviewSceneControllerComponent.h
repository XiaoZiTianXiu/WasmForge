// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ActorComponent.h"

#include "PreviewSceneControllerComponent.generated.h"

#define UE_API CHAOSRIGIDASSETENGINE_API

struct FChaosSolverConfiguration;

/**
 * Controller for simulation solver interaction in a dataflow preview scene
 */
UCLASS(MinimalAPI, meta = (BlueprintSpawnableComponent))
class UPreviewSceneControllerComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category= PreviewSceneControl)
	UE_API void ApplySolverConfig(const FChaosSolverConfiguration& Config);

	UFUNCTION(BlueprintCallable, Category= PreviewSceneControl)
	UE_API void EnableAsyncTick(float InAsyncDt);

	UFUNCTION(BlueprintCallable, Category= PreviewSceneControl)
	UE_API void DisableAsyncTick();

private:
};

#undef UE_API