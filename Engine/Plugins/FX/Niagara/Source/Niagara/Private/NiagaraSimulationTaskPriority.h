// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/TaskGraphInterfaces.h"
#include "Engine/EngineBaseTypes.h"

namespace NiagaraSimulationTaskPriority
{
	extern void Initialize();
	extern ENamedThreads::Type GetPostActorTickPriority();
	extern ENamedThreads::Type GetTickGroupPriority(ETickingGroup TickGroup, bool bCanOverlapTickGroups);
}
