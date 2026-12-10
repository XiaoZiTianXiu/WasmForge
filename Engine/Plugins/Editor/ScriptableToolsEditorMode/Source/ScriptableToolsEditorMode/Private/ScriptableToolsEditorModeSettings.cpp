// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScriptableToolsEditorModeSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ScriptableToolsEditorModeSettings)


#define LOCTEXT_NAMESPACE "ScriptableToolsEditorModeSettings"


FText UScriptableToolsModeCustomizationSettings::GetSectionText() const
{
	return LOCTEXT("ScriptableModeSettingsName", "Scriptable Tools Mode");
}

FText UScriptableToolsModeCustomizationSettings::GetSectionDescription() const
{
	return LOCTEXT("ScriptableModeSettingsDescription", "Configure the Scriptable Tools Editor Mode plugin");
}


#undef LOCTEXT_NAMESPACE