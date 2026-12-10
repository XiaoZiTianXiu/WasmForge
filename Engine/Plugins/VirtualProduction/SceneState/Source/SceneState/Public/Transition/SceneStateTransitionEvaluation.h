// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

struct FSceneState;
struct FSceneStateExecutionContext;
struct FSceneStateMachine;
struct FSceneStateMachineInstance;

namespace UE::SceneState
{

/** The parameters required for transition evaluation */
struct FTransitionEvaluationParams
{
	/** The current execution context */
	const FSceneStateExecutionContext& ExecutionContext;
	/** The state machine the transition resides in */
	const FSceneStateMachine& StateMachine;
	/** The state machine instance data corresponding to the above state machine */
	const FSceneStateMachineInstance& StateMachineInstance;
	/** The state containing the transition as an exit transition */
	const FSceneState& SourceState;
};

} // UE::SceneState
