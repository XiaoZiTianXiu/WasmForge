// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateDebugStateExecutor.h"
#include "SceneStateTemplateData.h"

namespace UE::SceneState::Editor
{

const FSceneState* FDebugStateExecutor::GetState(const FSceneStateExecutionContext& InExecutionContext) const
{
	if (const USceneStateTemplateData* TemplateData = InExecutionContext.GetTemplateData())
	{
		return TemplateData->FindStateFromNode(GetNodeKey());
	}
	return nullptr;
}

void FDebugStateExecutor::OnStart(const FSceneStateExecutionContext& InExecutionContext)
{
	if (const FSceneState* State = GetState(InExecutionContext))
	{
		State->Enter(InExecutionContext);
		ConditionallyExit(InExecutionContext, *State);
	}
}

void FDebugStateExecutor::OnTick(const FSceneStateExecutionContext& InExecutionContext, float InDeltaSeconds)
{
	if (const FSceneState* State = GetState(InExecutionContext))
	{
		State->Tick(InExecutionContext, InDeltaSeconds);
		ConditionallyExit(InExecutionContext, *State);
	}
}

void FDebugStateExecutor::OnExit(const FSceneStateExecutionContext& InExecutionContext)
{
	if (const FSceneState* State = GetState(InExecutionContext))
	{
		State->Exit(InExecutionContext);
	}
}

void FDebugStateExecutor::ConditionallyExit(const FSceneStateExecutionContext& InExecutionContext, const FSceneState& InState)
{
	if (!InState.HasPendingTasks(InExecutionContext))
	{
		Exit();
	}
}

} // UE::SceneState::Editor
