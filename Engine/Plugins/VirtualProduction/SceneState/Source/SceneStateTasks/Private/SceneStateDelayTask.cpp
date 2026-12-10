// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateDelayTask.h"
#include "Tasks/SceneStateTaskExecutionContext.h"

FSceneStateDelayTask::FSceneStateDelayTask()
{
	SetFlags(ESceneStateTaskFlags::Ticks);
}

#if WITH_EDITOR
const UScriptStruct* FSceneStateDelayTask::OnGetTaskInstanceType() const
{
	return FInstanceDataType::StaticStruct();
}
#endif

void FSceneStateDelayTask::OnStart(const FSceneStateExecutionContext& InContext, FStructView InTaskInstance) const
{
	FInstanceDataType& Instance = InTaskInstance.Get<FInstanceDataType>();
	Instance.ElapsedTime = 0.f;

	if (Instance.Delay < UE_SMALL_NUMBER)
	{
		Finish(InContext, InTaskInstance);
	}
}

void FSceneStateDelayTask::OnTick(const FSceneStateExecutionContext& InContext, FStructView InTaskInstance, float InDeltaSeconds) const
{
	FInstanceDataType& Instance = InTaskInstance.Get<FInstanceDataType>();
	Instance.ElapsedTime += InDeltaSeconds;

	if (Instance.ElapsedTime >= Instance.Delay)
	{
		Finish(InContext, InTaskInstance);
	}
}
