// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::SceneState::Graph
{

/** Type of state machine node */
enum class EStateMachineNodeType : uint8
{
	Unspecified,
	Entry,
	Exit,
	State,
	Transition,
	Task,
	Conduit,
};

} // UE::SceneState::Graph
