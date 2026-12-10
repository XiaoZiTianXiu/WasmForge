// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelingToolsEditorModeSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModelingToolsEditorModeSettings)


#define LOCTEXT_NAMESPACE "ModelingToolsEditorModeSettings"


FText UModelingToolsEditorModeSettings::GetSectionText() const 
{ 
	return LOCTEXT("ModelingModeSettingsName", "Modeling Mode"); 
}

FText UModelingToolsEditorModeSettings::GetSectionDescription() const
{
	return LOCTEXT("ModelingModeSettingsDescription", "Configure the Modeling Tools Editor Mode plugin");
}


FText UModelingToolsModeCustomizationSettings::GetSectionText() const 
{ 
	return LOCTEXT("ModelingModeSettingsName", "Modeling Mode"); 
}

FText UModelingToolsModeCustomizationSettings::GetSectionDescription() const
{
	return LOCTEXT("ModelingModeSettingsDescription", "Configure the Modeling Tools Editor Mode plugin");
}


#undef LOCTEXT_NAMESPACE
