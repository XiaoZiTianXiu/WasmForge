// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SourceFilteringAsyncTasks.h"

#include "SourceFilterManager.h"

void FActorFilterAsyncTask::DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	QUICK_SCOPE_CYCLE_COUNTER(FActorFilterAsyncTask);
	if (bRunAsAsync)
	{
		check(!IsInGameThread() || IsRunningDedicatedServer());
		Manager->ApplyAsyncFilters();
	}
	else
	{
		check(IsInGameThread());
		Manager->ApplyGameThreadFilters();
	}
}

void FActorFilterApplyAsyncTask::DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	check(!IsInGameThread() || IsRunningDedicatedServer());
	if (IsValidChecked(Manager->World) && !Manager->World->IsUnreachable())
	{
		QUICK_SCOPE_CYCLE_COUNTER(FActorFilterApplyAsyncTask);
		Manager->ApplyFilterResults();
	}
}

void FActorFilterDrawStateAsyncTask::DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
{
	check(IsInGameThread() || IsRunningDedicatedServer());
	if (IsValidChecked(Manager->World) && !Manager->World->IsUnreachable())
	{
		QUICK_SCOPE_CYCLE_COUNTER(FActorFilterDrawStateAsyncTask);
		Manager->DrawFilterResults();
	}
}
