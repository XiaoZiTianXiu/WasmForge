// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFStateTreeTestTypes.h"

// Kept unguarded (like NotifyHandlerTestTypes.cpp) so the always-emitted USTRUCT reflection resolves the vtable.
EStateTreeRunStatus FUAFSendEventTask::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	++InstanceData.Ticks;
	if (InstanceData.Ticks == SendOnTick && EventTag.IsValid())
	{
		Context.SendEvent(EventTag);
	}
	return EStateTreeRunStatus::Running;
}
