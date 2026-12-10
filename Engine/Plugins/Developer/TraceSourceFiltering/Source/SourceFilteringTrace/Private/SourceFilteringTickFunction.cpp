// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceFilteringTickFunction.h"


#include "TraceSourceFilteringSettings.h"
#include "SourceFilterManager.h"

void FSourceFilteringTickFunction::ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	check(CurrentThread == ENamedThreads::GameThread);
	
	if (TickGroup == ETickingGroup::TG_PrePhysics)
	{
		Manager->SetupAsyncTasks(CurrentThread);
	}
	else if (TickGroup == ETickingGroup::TG_LastDemotable)
	{
		// In case the system is drawing the filtering state the GT should wait for this async task
		if (Manager->Settings->bDrawFilteringStates && IsValidRef(Manager->DrawTask))
		{
			MyCompletionGraphEvent->DontCompleteUntil(Manager->DrawTask);
		}
	}
}

FString FSourceFilteringTickFunction::DiagnosticMessage()
{
	return TEXT("FSourceFilteringTickFunction");
}
