// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR
#include "Debug/SceneStateDebugStateContext.h"
#include "SceneStateExecutionContext.h"
#include "SceneStateExecutionContextRegistry.h"

namespace UE::SceneState
{

FDebugStateContext::FDebugStateContext(uint16 InStateIndex, const FSceneStateInstance& InStateInstance)
	: StateIndex(InStateIndex)
	, StateInstanceId(InStateInstance.GetInstanceId())
{
}

bool FDebugStateContext::Equals(const FDebugStateContext& InOther) const
{
	return StateIndex == InOther.StateIndex
		&& StateInstanceId == InOther.StateInstanceId;
}

} // UE::SceneState

#endif // WITH_EDITOR
