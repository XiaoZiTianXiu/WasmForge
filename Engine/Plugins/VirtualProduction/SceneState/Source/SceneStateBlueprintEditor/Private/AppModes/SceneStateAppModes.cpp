// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateAppModes.h"
#include "BlueprintEditorModes.h"
#include "Internationalization/Text.h"

#define LOCTEXT_NAMESPACE "SceneStateAppModes"

namespace UE::SceneState::Editor
{

const FName FAppModes::Blueprint(FBlueprintEditorApplicationModes::StandardBlueprintEditorMode);

FText FAppModes::GetAppModeDisplayName(FName InAppMode)
{
	if (InAppMode == Blueprint)
	{
		return LOCTEXT("Blueprint", "Blueprint");
	}

	return FText::GetEmpty();
}

} // UE::SceneState::Editor

#undef LOCTEXT_NAMESPACE
