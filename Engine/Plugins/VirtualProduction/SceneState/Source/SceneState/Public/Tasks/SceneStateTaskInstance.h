// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStateEnums.h"
#include "SceneStateTaskInstance.generated.h"

/** Represents the Instance Data of a Task */
USTRUCT()
struct FSceneStateTaskInstance
{
	GENERATED_BODY()

	UE_DEPRECATED(5.8, "Status has been moved outside of task instance and now managed by the execution context ")
	UE::SceneState::EExecutionStatus GetStatus() const
	{
		return UE::SceneState::EExecutionStatus::NotStarted;
	}
};
