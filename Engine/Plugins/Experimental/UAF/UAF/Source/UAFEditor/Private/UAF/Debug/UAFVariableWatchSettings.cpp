// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFVariableWatchSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFVariableWatchSettings)

const FUAFVariableWatchWorkspaceState* UUAFVariableWatchSettings::FindWorkspaceState(const FSoftObjectPath& InWorkspacePath) const
{
	return Workspaces.FindByPredicate([&InWorkspacePath](const FUAFVariableWatchWorkspaceState& InState)
	{
		return InState.WorkspacePath == InWorkspacePath;
	});
}

void UUAFVariableWatchSettings::SetWorkspaceState(const FSoftObjectPath& InWorkspacePath, const FUAFVariableWatchWorkspaceState& InState)
{
	if (InWorkspacePath.IsNull())
	{
		return;
	}

	const int32 ExistingIndex = Workspaces.IndexOfByPredicate([&InWorkspacePath](const FUAFVariableWatchWorkspaceState& InExistingState)
	{
		return InExistingState.WorkspacePath == InWorkspacePath;
	});

	if (InState.Entries.IsEmpty() && InState.Groups.IsEmpty())
	{
		if (ExistingIndex == INDEX_NONE)
		{
			return;
		}
		Workspaces.RemoveAt(ExistingIndex);
	}
	else
	{
		FUAFVariableWatchWorkspaceState& Target = ExistingIndex != INDEX_NONE ? Workspaces[ExistingIndex] : Workspaces.AddDefaulted_GetRef();
		Target = InState;
		Target.WorkspacePath = InWorkspacePath;
	}

	SaveConfig();
}
