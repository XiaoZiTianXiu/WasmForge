// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioInsightsPluginTemplate.h"

#include "PluginDescriptor.h"

FAudioInsightsPluginTemplateDescription::FAudioInsightsPluginTemplateDescription(FText InName, FText InDescription, FString InOnDiskPath)
	: FPluginTemplateDescription(InName, InDescription, InOnDiskPath, /*bCanContainContent=*/ true, EHostType::EditorAndProgram)
{
}

void FAudioInsightsPluginTemplateDescription::UpdatePluginNameTextWhenTemplateSelected(FText& OutPluginNameText)
{
	OutPluginNameText = FText::FromString("AudioInsightsTemplate");
}

void FAudioInsightsPluginTemplateDescription::UpdatePluginNameTextWhenTemplateUnselected(FText& OutPluginNameText)
{
	OutPluginNameText = FText::GetEmpty();
}

void FAudioInsightsPluginTemplateDescription::CustomizeDescriptorBeforeCreation(FPluginDescriptor& Descriptor)
{
	FPluginReferenceDescriptor& NewPluginRefDesc = Descriptor.Plugins.AddDefaulted_GetRef();
	
	NewPluginRefDesc.Name = "AudioInsights";
	NewPluginRefDesc.bEnabled = true;
	NewPluginRefDesc.bOptional = false;
}
