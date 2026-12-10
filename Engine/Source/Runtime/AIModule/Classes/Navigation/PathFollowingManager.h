// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "AI/NavigationSystemBase.h"
#include "PathFollowingManager.generated.h"

class AController;


UCLASS(MinimalAPI)
class UPathFollowingManager : public UObject, public IPathFollowingManagerInterface
{
	GENERATED_BODY()
public:
	AIMODULE_API UPathFollowingManager(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	static AIMODULE_API void StopMovement(const AController& Controller);
	static AIMODULE_API bool IsFollowingAPath(const AController& Controller);
};
