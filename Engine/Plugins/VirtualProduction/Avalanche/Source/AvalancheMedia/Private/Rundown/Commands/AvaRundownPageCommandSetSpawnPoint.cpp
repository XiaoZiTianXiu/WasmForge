// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownPageCommandSetSpawnPoint.h"

#define LOCTEXT_NAMESPACE "AvaRundownPageCommandSetSpawnPoint"

FText FAvaRundownPageCommandSetSpawnPoint::GetDescription() const
{
	return LOCTEXT("Command_Description", "Set Spawn Point");
}

bool FAvaRundownPageCommandSetSpawnPoint::HasTransitionLogic() const
{
	return false;
}

FString FAvaRundownPageCommandSetSpawnPoint::GetTransitionLayerString(const FString& InSeparator) const
{
	return TEXT("");
}

bool FAvaRundownPageCommandSetSpawnPoint::CanExecuteOnLoad(FAvaRundownPageCommandContext& InContext, FString* OutFailureReason) const
{
	return true;
}

bool FAvaRundownPageCommandSetSpawnPoint::ExecuteOnLoad(FAvaRundownPageCommandContext& InContext, FString& OutLoadOptions) const
{
	OutLoadOptions += FString::Printf(TEXT(" -SpawnPointTag=\"%s\""), *SpawnPointTag.ToString());
	return true;
}

#undef LOCTEXT_NAMESPACE