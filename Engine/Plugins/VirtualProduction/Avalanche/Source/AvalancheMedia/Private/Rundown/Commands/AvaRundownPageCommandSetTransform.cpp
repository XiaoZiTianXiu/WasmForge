// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownPageCommandSetTransform.h"

#define LOCTEXT_NAMESPACE "AvaRundownPageCommandSetTransform"

FText FAvaRundownPageCommandSetTransform::GetDescription() const
{
	return LOCTEXT("Command_Description", "Set Transform");
}

bool FAvaRundownPageCommandSetTransform::HasTransitionLogic() const
{
	return false;
}

FString FAvaRundownPageCommandSetTransform::GetTransitionLayerString(const FString& InSeparator) const
{
	return TEXT("");
}

bool FAvaRundownPageCommandSetTransform::CanExecuteOnLoad(FAvaRundownPageCommandContext& InContext, FString* OutFailureReason) const
{
	return true;
}

bool FAvaRundownPageCommandSetTransform::ExecuteOnLoad(FAvaRundownPageCommandContext& InContext, FString& OutLoadOptions) const
{
	OutLoadOptions += FString::Printf(TEXT(" -Transform=\"%s\""), *Transform.ToString());
	return true;
}

#undef LOCTEXT_NAMESPACE